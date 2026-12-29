# Troubleshooting
Log file: %LOCALAPPDATA%\AIAnimationStudio\AIAnimationStudio\studio.log (keys and tokens are masked; still check before sharing).

| Problem | What to try |
|---|---|
| Windows warns about the installer | The app is not code-signed. Use More info, then Run anyway, only for a build you made. |
| MP4 export fails | Install FFmpeg, then locate ffmpeg.exe when asked. Read the message; it ends with FFmpeg's error. |
| No sound | Check the track volume and start frame (right-click the waveform) and the Windows output device. |
| "Audio unavailable" or a grey crossed picture | The file moved. Put it back where it was relative to the project. |
| AI request fails | Check the key, billing and quota in Google AI Studio, and the model name. |
| Lip-sync does nothing useful | Pick the dialogue track; check mouth order (loudness) or names A-D (Rhubarb). |
| Work lost in a crash | Restart and accept the restore offer, or open a .bak1 to .bak3 file. |
| Cannot click a shape | It may be locked or hidden: select it in Layers, then Ctrl+L or Ctrl+H. |
| Playback is slow | Reduce blur, shadow and onion skin frames. |
