#include "KeyStore.h"

#if JUCE_WINDOWS
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <wincrypt.h>
 #pragma comment (lib, "crypt32.lib")
#endif

namespace KeyStore
{
static juce::File keyFile()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
               .getChildFile ("PromptSampler")
               .getChildFile ("keys.dat");
}

// Extra secret mixed into the encryption so other apps using DPAPI can't read this blob by accident.
static const char entropyText[] = "PromptSampler.keys.v1";

#if JUCE_WINDOWS
static bool protect (const juce::MemoryBlock& plain, juce::MemoryBlock& out)
{
    DATA_BLOB in { (DWORD) plain.getSize(), (BYTE*) plain.getData() };
    DATA_BLOB entropy { (DWORD) (sizeof (entropyText) - 1), (BYTE*) entropyText };
    DATA_BLOB result {};
    if (! CryptProtectData (&in, L"PromptSampler", &entropy, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &result))
        return false;
    out.replaceAll (result.pbData, result.cbData);
    SecureZeroMemory (result.pbData, result.cbData);
    LocalFree (result.pbData);
    return true;
}

static bool unprotect (const juce::MemoryBlock& cipher, juce::MemoryBlock& out)
{
    DATA_BLOB in { (DWORD) cipher.getSize(), (BYTE*) cipher.getData() };
    DATA_BLOB entropy { (DWORD) (sizeof (entropyText) - 1), (BYTE*) entropyText };
    DATA_BLOB result {};
    if (! CryptUnprotectData (&in, nullptr, &entropy, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &result))
        return false;
    out.replaceAll (result.pbData, result.cbData);
    SecureZeroMemory (result.pbData, result.cbData);
    LocalFree (result.pbData);
    return true;
}
#else
// Other platforms are not supported yet: refuse to store keys rather than store them unencrypted.
static bool protect (const juce::MemoryBlock&, juce::MemoryBlock&) { return false; }
static bool unprotect (const juce::MemoryBlock&, juce::MemoryBlock&) { return false; }
#endif

Keys load()
{
    Keys keys;
    juce::MemoryBlock cipher, plain;
    if (! keyFile().loadFileAsData (cipher) || cipher.isEmpty() || ! unprotect (cipher, plain))
        return keys;

    const auto parsed = juce::JSON::parse (plain.toString());
    keys.claude = parsed["claude"].toString().trim();
    keys.stability = parsed["stability"].toString().trim();
    plain.fillWith (0);
    return keys;
}

bool save (const Keys& keys)
{
    juce::DynamicObject::Ptr obj = new juce::DynamicObject();
    obj->setProperty ("claude", keys.claude.trim());
    obj->setProperty ("stability", keys.stability.trim());
    auto json = juce::JSON::toString (juce::var (obj.get()), true);

    juce::MemoryBlock plain (json.toRawUTF8(), json.getNumBytesAsUTF8()), cipher;
    const bool ok = protect (plain, cipher);
    plain.fillWith (0);
    if (! ok)
        return false;

    auto file = keyFile();
    file.getParentDirectory().createDirectory();
    return file.replaceWithData (cipher.getData(), cipher.getSize());
}

void clear()
{
    auto file = keyFile();
    if (file.existsAsFile())
    {
        // Overwrite before deleting so the encrypted blob doesn't linger on disk.
        juce::MemoryBlock zeros ((size_t) file.getSize(), true);
        file.replaceWithData (zeros.getData(), zeros.getSize());
        file.deleteFile();
    }
}

juce::String mask (const juce::String& key)
{
    if (key.isEmpty())
        return {};
    return "saved (...." + key.getLastCharacters (4) + ")";
}
}
