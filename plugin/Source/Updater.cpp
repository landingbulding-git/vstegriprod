#include "Updater.h"
#include <mutex>
#include <vector>

#if JUCE_WINDOWS
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <bcrypt.h>
 #pragma comment (lib, "bcrypt.lib")
#endif

#ifndef PROMPTSAMPLER_VERSION
 #define PROMPTSAMPLER_VERSION "0.0.0"
#endif

namespace
{
const char* manifestUrl  = "https://github.com/landingbulding-git/vstegriprod/releases/download/latest/latest.json";
const char* signatureUrl = "https://github.com/landingbulding-git/vstegriprod/releases/download/latest/latest.json.sig";
const char* trustedPrefix = "https://github.com/landingbulding-git/vstegriprod/";

// Public half of the update-signing key (RSA-3072, exponent 65537). The private half
// lives only in the repository's UPDATE_SIGNING_KEY secret and the owner's backup.
const char* publicModulusHex = "C3E77E673EBBA3FC56E062490EC7191EBE1DAB1A07A7F22881DCE52462172EFD1473C28D4EDDD733FE9C34904CF03EB044AA5A8A256997E8BE848D82A6438C0A21EA1AF28CA440C066F94D990BE943EEB6FC9C545BFBD77F20F0574AE353D46567D107A559CCA0BE7B9963AC481EEBF74618F1A8678A758C4AA04BAD88309CC7FB38FFE5CC7AE60C48916FE304327281D083408E82CFC53038F3317CDAB1564E0E2EC6448BE4D8EE20FEFF6A725F623F5E240FD338CE8FE8E079DF33DCDF2BA64BCBD32D44AC1A78EBEAC609262217830992219F7C967C2A5FCC9E1D12D09234601F853E807DEF8F730FC6A3C5D7BF285C88A98BD7795A143B5A9F5C210896DC8AB6989C7CBD6B06F123F8B81BB052FCF943B3F29ACA60220EE5134407BCCEEDBF99E09CA77706F5589D19E3DCC3F5F2E0C98402D7B9985C1BBAE614C35F8D324620A133522A8A1049CAA4868C1D255360A1420277F008BB4B86F8D1DA2680A3316CC53DCD2E4694D9A4322F5353232A556112C25C2F6DEEBA6A9CD2FEEBD425";

struct Manifest
{
    juce::String version, url, sha256;
    juce::int64 size = 0;
};

std::mutex stateLock;
Manifest cached;
bool haveCached = false;
double lastCheckMs = 0.0;
std::atomic<bool> helperStarted { false };

int compareVersions (const juce::String& a, const juce::String& b)
{
    juce::StringArray x, y;
    x.addTokens (a, ".", "");
    y.addTokens (b, ".", "");
    for (int i = 0; i < juce::jmax (x.size(), y.size()); ++i)
    {
        const int p = x[i].getIntValue(), q = y[i].getIntValue();
        if (p != q)
            return p < q ? -1 : 1;
    }
    return 0;
}

bool download (const juce::String& url, juce::MemoryBlock& out, int timeoutMs, size_t maxBytes)
{
    juce::URL u (url);
    juce::WebInputStream stream (u, false);
    stream.withConnectionTimeout (timeoutMs).withNumRedirectsToFollow (5);
    if (! stream.connect (nullptr) || stream.getStatusCode() != 200)
        return false;
    out.reset();
    stream.readIntoMemoryBlock (out, (juce::ssize_t) maxBytes + 1);
    return out.getSize() > 0 && out.getSize() <= maxBytes;
}

#if JUCE_WINDOWS
bool sha256 (const void* data, size_t size, juce::uint8 out[32])
{
    BCRYPT_ALG_HANDLE alg = nullptr;
    if (! BCRYPT_SUCCESS (BCryptOpenAlgorithmProvider (&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0)))
        return false;
    const auto status = BCryptHash (alg, nullptr, 0, (PUCHAR) data, (ULONG) size, out, 32);
    BCryptCloseAlgorithmProvider (alg, 0);
    return BCRYPT_SUCCESS (status);
}

juce::String sha256Hex (const juce::MemoryBlock& data)
{
    juce::uint8 hash[32];
    if (! sha256 (data.getData(), data.getSize(), hash))
        return {};
    return juce::String::toHexString (hash, 32, 0).toLowerCase();
}

// RSA PKCS#1 v1.5 with SHA-256, as made by "openssl dgst -sha256 -sign".
bool signatureIsValid (const juce::MemoryBlock& message, const juce::MemoryBlock& signature)
{
    juce::MemoryBlock modulus;
    modulus.loadFromHexString (publicModulusHex);
    if (modulus.getSize() != 384 || signature.getSize() != 384)
        return false;

    const juce::uint8 exponent[] = { 0x01, 0x00, 0x01 };
    std::vector<juce::uint8> blob (sizeof (BCRYPT_RSAKEY_BLOB) + sizeof (exponent) + modulus.getSize());
    auto* header = reinterpret_cast<BCRYPT_RSAKEY_BLOB*> (blob.data());
    header->Magic = BCRYPT_RSAPUBLIC_MAGIC;
    header->BitLength = 3072;
    header->cbPublicExp = sizeof (exponent);
    header->cbModulus = (ULONG) modulus.getSize();
    header->cbPrime1 = 0;
    header->cbPrime2 = 0;
    memcpy (blob.data() + sizeof (BCRYPT_RSAKEY_BLOB), exponent, sizeof (exponent));
    memcpy (blob.data() + sizeof (BCRYPT_RSAKEY_BLOB) + sizeof (exponent), modulus.getData(), modulus.getSize());

    juce::uint8 hash[32];
    if (! sha256 (message.getData(), message.getSize(), hash))
        return false;

    BCRYPT_ALG_HANDLE alg = nullptr;
    if (! BCRYPT_SUCCESS (BCryptOpenAlgorithmProvider (&alg, BCRYPT_RSA_ALGORITHM, nullptr, 0)))
        return false;

    bool ok = false;
    BCRYPT_KEY_HANDLE key = nullptr;
    if (BCRYPT_SUCCESS (BCryptImportKeyPair (alg, nullptr, BCRYPT_RSAPUBLIC_BLOB, &key, blob.data(), (ULONG) blob.size(), 0)))
    {
        BCRYPT_PKCS1_PADDING_INFO padding { BCRYPT_SHA256_ALGORITHM };
        ok = BCRYPT_SUCCESS (BCryptVerifySignature (key, &padding, hash, 32, (PUCHAR) signature.getData(),
                                                    (ULONG) signature.getSize(), BCRYPT_PAD_PKCS1));
        BCryptDestroyKey (key);
    }
    BCryptCloseAlgorithmProvider (alg, 0);
    return ok;
}

// Fetches and verifies the release manifest. Cached for 6 hours across all plugin instances.
bool fetchManifest (Manifest& result)
{
    std::lock_guard<std::mutex> lock (stateLock);
    const double now = juce::Time::getMillisecondCounterHiRes();
    if (lastCheckMs > 0.0 && now - lastCheckMs < 6.0 * 3600.0 * 1000.0)
    {
        result = cached;
        return haveCached;
    }
    lastCheckMs = now;
    haveCached = false;

    juce::MemoryBlock manifestBytes, signature;
    if (! download (manifestUrl, manifestBytes, 15000, 64 * 1024)
        || ! download (signatureUrl, signature, 15000, 4096)
        || ! signatureIsValid (manifestBytes, signature))
        return false;

    const auto json = juce::JSON::parse (manifestBytes.toString());
    Manifest m;
    m.version = json["version"].toString();
    m.url = json["url"].toString();
    m.sha256 = json["sha256"].toString().toLowerCase();
    m.size = (juce::int64) json["size"];
    if (m.version.isEmpty() || m.sha256.length() != 64 || ! m.url.startsWith (trustedPrefix)
        || m.size <= 0 || m.size > 64 * 1024 * 1024)
        return false;

    cached = m;
    haveCached = true;
    result = m;
    return true;
}

juce::File updatesFolder()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
               .getChildFile ("PromptSampler").getChildFile ("updates");
}

juce::File relaunchFlag() { return updatesFolder().getChildFile ("reopen-host.flag"); }

const char* helperScript = R"(param([int]$HostPid, [string]$Installer, [string]$Sha256, [string]$HostExe, [string]$Flag)
# PromptSampler updater: waits for the DAW to close, then installs the downloaded update.
$ErrorActionPreference = 'SilentlyContinue'
Wait-Process -Id $HostPid
Start-Sleep -Seconds 2
$ok = $false
if ((Get-FileHash -Path $Installer -Algorithm SHA256).Hash.ToLower() -eq $Sha256) {
  try {
    $p = Start-Process -FilePath $Installer -ArgumentList '/VERYSILENT','/SUPPRESSMSGBOXES','/NORESTART','/SP-' -Verb RunAs -PassThru -Wait -ErrorAction Stop
    $ok = ($p.ExitCode -eq 0)
  } catch {}
}
if (Test-Path $Flag) {
  Remove-Item $Flag
  if ($HostExe) { Start-Process -FilePath $HostExe }
}
if ($ok) { Remove-Item $Installer }
)";

bool launchHelper (const juce::File& installer, const juce::String& sha)
{
    const auto script = updatesFolder().getChildFile ("install-update.ps1");
    if (! script.replaceWithText (helperScript, false, false, "\r\n"))
        return false;

    wchar_t exePath[MAX_PATH * 2] = {};
    GetModuleFileNameW (nullptr, exePath, (DWORD) (MAX_PATH * 2));

    juce::String cmd;
    cmd << "powershell.exe -NoProfile -NonInteractive -WindowStyle Hidden -ExecutionPolicy Bypass -File \""
        << script.getFullPathName() << "\" -HostPid " << (int) GetCurrentProcessId()
        << " -Installer \"" << installer.getFullPathName() << "\" -Sha256 " << sha
        << " -HostExe \"" << juce::String (exePath) << "\" -Flag \"" << relaunchFlag().getFullPathName() << "\"";

    std::vector<wchar_t> commandLine;
    for (auto p = cmd.toWideCharPointer(); *p != 0; ++p)
        commandLine.push_back (*p);
    commandLine.push_back (0);

    for (DWORD extra : { (DWORD) CREATE_BREAKAWAY_FROM_JOB, (DWORD) 0 })
    {
        STARTUPINFOW si {};
        si.cb = sizeof (si);
        si.dwFlags = STARTF_USESHOWWINDOW;
        si.wShowWindow = SW_HIDE;
        PROCESS_INFORMATION pi {};
        if (CreateProcessW (nullptr, commandLine.data(), nullptr, nullptr, FALSE,
                            CREATE_NO_WINDOW | CREATE_NEW_PROCESS_GROUP | extra,
                            nullptr, nullptr, &si, &pi))
        {
            CloseHandle (pi.hThread);
            CloseHandle (pi.hProcess);
            return true;
        }
    }
    return false;
}

struct WindowSearch
{
    DWORD pid = 0;
    HWND best = nullptr;
    long long bestArea = 0;
};

BOOL CALLBACK findMainWindow (HWND hwnd, LPARAM param)
{
    auto& search = *reinterpret_cast<WindowSearch*> (param);
    DWORD pid = 0;
    GetWindowThreadProcessId (hwnd, &pid);
    if (pid == search.pid && IsWindowVisible (hwnd) && GetWindow (hwnd, GW_OWNER) == nullptr)
    {
        RECT r {};
        GetWindowRect (hwnd, &r);
        const long long area = (long long) (r.right - r.left) * (r.bottom - r.top);
        if (area > search.bestArea)
        {
            search.bestArea = area;
            search.best = hwnd;
        }
    }
    return TRUE;
}

// Same as clicking the main window's close button: Studio One asks to save unsaved songs.
void closeHostWindow()
{
    WindowSearch search;
    search.pid = GetCurrentProcessId();
    EnumWindows (findMainWindow, reinterpret_cast<LPARAM> (&search));
    if (search.best != nullptr)
        PostMessageW (search.best, WM_CLOSE, 0, 0);
}
#endif
} // namespace

//==============================================================================
Updater::Updater() = default;

Updater::~Updater()
{
    alive->store (false);
    pool.removeAllJobs (true, 20000);
}

juce::String Updater::currentVersion() { return PROMPTSAMPLER_VERSION; }

bool Updater::isScheduled() { return helperStarted.load(); }

void Updater::post (std::function<void()> fn)
{
    std::weak_ptr<std::atomic<bool>> weak = alive;
    juce::MessageManager::callAsync ([weak, fn = std::move (fn)]
    {
        if (auto a = weak.lock())
            if (a->load())
                fn();
    });
}

void Updater::checkAsync (std::function<void (Info)> callback)
{
   #if JUCE_WINDOWS
    pool.addJob ([this, callback]
    {
        Info info;
        Manifest m;
        if (fetchManifest (m) && compareVersions (m.version, currentVersion()) > 0)
        {
            info.available = true;
            info.version = m.version;
        }
        post ([callback, info] { callback (info); });
    });
   #else
    juce::ignoreUnused (callback);
   #endif
}

void Updater::installAsync (bool closeHostNow, std::function<void (bool, juce::String)> callback)
{
   #if JUCE_WINDOWS
    pool.addJob ([this, closeHostNow, callback]
    {
        auto finish = [this, callback, closeHostNow] (bool ok, juce::String message)
        {
            post ([callback, ok, message, closeHostNow]
            {
                callback (ok, message);
                if (ok && closeHostNow)
                    closeHostWindow();
            });
        };

        updatesFolder().createDirectory();
        if (closeHostNow)
            relaunchFlag().create();
        else if (! helperStarted)
            relaunchFlag().deleteFile();

        if (helperStarted)
        {
            finish (true, closeHostNow ? "Closing Studio One to install the update..."
                                       : "Update ready: it installs when you close Studio One.");
            return;
        }

        Manifest m;
        if (! fetchManifest (m))
        {
            finish (false, "Could not check for updates. Try again later.");
            return;
        }

        juce::MemoryBlock installer;
        if (! download (m.url, installer, 30000, (size_t) m.size)
            || (juce::int64) installer.getSize() != m.size
            || sha256Hex (installer) != m.sha256)
        {
            finish (false, "The update download failed its safety check, so it was not installed.");
            return;
        }

        const auto file = updatesFolder().getChildFile ("PromptSampler-Setup-" + m.version + ".exe");
        if (! file.replaceWithData (installer.getData(), installer.getSize()) || ! launchHelper (file, m.sha256))
        {
            finish (false, "Could not prepare the update.");
            return;
        }

        helperStarted = true;
        finish (true, closeHostNow ? "Closing Studio One to install the update..."
                                   : "Update " + m.version + " ready: it installs when you close Studio One.");
    });
   #else
    juce::ignoreUnused (closeHostNow);
    callback (false, "Automatic updates are only available on Windows.");
   #endif
}
