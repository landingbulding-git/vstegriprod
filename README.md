# PromptSampler

Type a description in Studio One, such as *"dirty, vinyl-crackly drum loop, 92 BPM"* or
*"glassy bell effect"*, and get a WAV sample you can drag onto a track.

## Install (Windows)

1. Download **PromptSampler-Setup.exe** from
   [Releases → latest](https://github.com/landingbulding-git/vstegriprod/releases/tag/latest).
2. Run it. Windows may say "Windows protected your PC" (the installer isn't code-signed yet):
   click **More info → Run anyway**.
3. In Studio One: **Options → Locations → VST Plug-Ins → Scan** (or restart Studio One).
4. Add **PromptSampler** as an instrument, click **Settings**, and paste your two keys:
   - **Claude**: console.anthropic.com → API Keys (add some credit under Billing)
   - **Stability AI**: platform.stability.ai → API Keys (new accounts get 25 free credits)

That's it: no Python, no extra programs.

## How it works

```
Studio One → PromptSampler.vst3
               1. Claude turns your words into a recipe (loop or one-shot, BPM, bars, length, prompt)
               2. Stability AI's Stable Audio 3.0 makes the audio in the cloud
               3. Clean-up: exact loop length, trimmed one-shots, normalized, root note detected
               → WAV in Documents\PromptSampler
```

- Cost: 8 Stability credits ($0.08) per sample; "4 takes" = 4 samples. Claude adds a fraction of a cent.
- Without a Claude key it still works: your text goes to Stability as typed.
- The plugin is also a basic sampler: MIDI notes play the selected sample, original pitch on C3.

## Using it

1. Type a description and press **Generate** (or Enter).
2. **Auto / Loop / One-shot**: Auto lets Claude decide from your words.
3. Loops use the song tempo unless your text names a BPM.
4. **Takes** makes up to 4 variations at once.
5. Click a history entry, **Play** to audition, then **drag the waveform (or the history entry) onto a track**.

Every sample and its recipe is saved in `Documents\PromptSampler` (`history.jsonl` lists them).

## Your API keys

- Stored encrypted with Windows' own protection (DPAPI) in `%APPDATA%\PromptSampler\keys.dat`:
  only your Windows user on this PC can read them.
- Never stored in songs, presets, this repository or the installer. Sent only to Anthropic and Stability over HTTPS.
- **Settings → Remove keys** deletes them. Uninstalling does not delete them.
- Set a monthly spending limit in both the Claude Console and the Stability dashboard as a safety net.

## Updating

Download and run the newest `PromptSampler-Setup.exe` from Releases (close Studio One first). Your keys and samples stay.

## For developers

Every push to `main` builds the plugin and installer on GitHub Actions and replaces the `latest` release.
Local build: Visual Studio 2022 (C++ workload) + CMake, then `scripts\build_plugin.ps1`.

Code: `plugin/Source/`. `CloudApi` (Claude + Stability HTTP), `AudioTools` (clean-up, pitch),
`Generator` (pipeline), `KeyStore` (encrypted keys), `SettingsPanel`, `PluginEditor`, `PluginProcessor`.

## Licenses

Stable Audio API output may be used commercially (see Stability AI's terms). JUCE 8: Starter/AGPL terms.
