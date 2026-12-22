Bluvu Mosaic for Windows
========================

Needs Windows 10 or 11 (64-bit). Unzip this folder first; don't run it from inside the zip.

1. On the media server: double-click "Install media server.bat". The PC needs internet, because
   the NDI runtime is downloaded from NDI. NDI's installer opens: accept its licence and finish it.
   Then open http://localhost:8090 and set a PIN in Settings.

2. On each PC that drives screens: double-click "Install screen PC.bat" and type the media
   server's name or IP address. It needs no internet, only the media server.

3. In the editor on the media server, choose under Endpoints what each screen shows.

4. On every PC, turn on automatic Windows sign-in, so the wall comes back after a power cut.
   Microsoft's Autologon does it: https://learn.microsoft.com/sysinternals/downloads/autologon

To update: unzip the newer package and run the same .bat again, the media server first. Layouts,
media, settings and logs are kept. The wall is dark while a PC is updated.

To remove: Uninstall.bat.

Installed in C:\Program Files\Bluvu Mosaic. Logs are in its "logs" folder.
The open-source code used is credited in "licenses". NDI is a registered trademark of Vizrt NDI AB.
