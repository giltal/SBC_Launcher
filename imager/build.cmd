@echo off
rem Makes build\imager\SBC-Imager.exe with the compiler that is part of Windows. "build.cmd test" also makes the two programs for tests\imager.py.
setlocal
cd /d "%~dp0"
set N=%WINDIR%\Microsoft.NET\Framework64\v4.0.30319
set O=..\build\imager
if not exist %O% mkdir %O%
set R=/nologo /optimize /warn:4 /warnaserror /r:System.IO.Compression.dll /r:System.IO.Compression.FileSystem.dll
set U=/lib:%N%\WPF /r:PresentationFramework.dll /r:PresentationCore.dll /r:WindowsBase.dll /r:System.Xaml.dll /res:Window.xaml,Window.xaml
%N%\csc.exe %R% %U% /target:winexe /win32manifest:app.manifest /out:%O%\SBC-Imager.exe Core.cs Disks.cs Ui.cs || exit /b 1
if not "%1"=="test" exit /b 0
%N%\csc.exe %R% /out:%O%\imager-cli.exe Core.cs Disks.cs Cli.cs || exit /b 1
%N%\csc.exe %R% %U% /main:SbcImager.UiTest /out:%O%\imager-ui-test.exe Core.cs Disks.cs Ui.cs ..\tests\imager_ui.cs || exit /b 1
