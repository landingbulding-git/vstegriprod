# PromptSampler

Type a description in Studio One, such as *"dirty, vinyl-crackly drum loop, 92 BPM"* or
*"glassy bell effect"*, and get a WAV sample you can drag onto a track.

## How it works

```
Studio One 6
 └─ PromptSampler (VST3 instrument)      text box, Generate, waveform, history
       │  HTTP on 127.0.0.1:7861
       ▼
 PromptSampler engine (Python, same PC)
   1. Claude turns your words into a recipe (loop or one-shot, BPM, bars, length, model prompt)
   2. Stable Audio Open makes the audio on the GPU
   3. Clean-up: exact loop length, trimmed one-shots, normalized, root note detected
   → WAV in Documents\PromptSampler
```

- **Fast** mode (default) uses Stable Audio Open Small: up to about 11 s per sample.
- **HQ** mode uses Stable Audio Open 1.0: up to 47 s per sample, higher quality, much slower on a 6 GB card.
- Loops longer than the model can make are shortened to fewer bars automatically.
- The plugin is also a basic sampler: MIDI notes play the selected sample, with its original pitch on C3.

## One-time setup on the studio PC

You need:
- **Git** for Windows (git-scm.com)
- A **Claude API key**: console.anthropic.com → API Keys (add some credit under Billing)
- A **Hugging Face** account. Open both model pages and click to accept the license:
  - https://huggingface.co/stabilityai/stable-audio-open-small
  - https://huggingface.co/stabilityai/stable-audio-open-1.0 (only needed for HQ)

  Then create a *Read* token at huggingface.co/settings/tokens.

Steps:

1. Clone the repo:
   ```powershell
   git clone https://github.com/<you>/<repo>.git D:\PromptSampler
   ```
2. Set up the engine. It installs Python 3.10, PyTorch and the model tools, then asks for your keys:
   ```powershell
   powershell -ExecutionPolicy Bypass -File D:\PromptSampler\scripts\setup_engine.ps1
   ```
3. Start the engine: double-click `engine\start_engine.bat`. The first start downloads the model.
   Keep the window open, or let setup add it to Windows startup.
4. Get the plugin: on GitHub open **Actions → Build plugin → latest run → Artifacts → PromptSampler-VST3**,
   download it and unzip it into `Downloads\PromptSampler-VST3`.
5. Install the plugin (asks for admin rights):
   ```powershell
   powershell -ExecutionPolicy Bypass -File D:\PromptSampler\scripts\install_plugin.ps1
   ```
6. In Studio One, rescan plug-ins, then add **PromptSampler** as an instrument.

## Using it

1. Type a description and press **Generate** (or Enter).
2. **Auto / Loop / One-shot**: Auto lets Claude decide from your words.
3. Loops use the song tempo unless your text names a BPM.
4. **Takes** makes up to 4 variations of the same recipe.
5. Click a history entry to select it, **Play** to audition it, then **drag the waveform (or the history entry)
   onto a track**. From then on it's a normal audio file.

Every sample and its recipe is also saved in `Documents\PromptSampler` (`history.jsonl` lists them).

## Settings

Edit `engine\.env` (see `.env.example`), for example `PS_OUTPUT_DIR` to change where samples go,
or `PS_CLAUDE_MODEL` to use a different Claude model.

## Updating

```powershell
cd D:\PromptSampler; git pull
```
Restart the engine. If the plugin code changed, download the new artifact and run `install_plugin.ps1` again.

## Troubleshooting

- **"Engine not running"**: click *Start engine* in the plugin, or run `engine\start_engine.bat` and read its window.
- **401 / gated repo errors in the engine window**: accept the model license on Hugging Face and check `HF_TOKEN` in `engine\.env`.
- **"Claude unavailable"** in the status line: check `ANTHROPIC_API_KEY` and your Console credit. Generation still
  works, it just uses your words directly.
- **CUDA available: False**: update the NVIDIA driver.

## Licenses

Stable Audio Open models: Stability AI Community License (free for individuals and companies under
$1M yearly revenue; check it before commercial release). JUCE: free under the JUCE 8 Starter/AGPL terms
for personal use.
