; Side-by-side installer. Installs under Program Files\BambuOrca-Studio and does not
; replace a stock Bambu Studio installation. User config stays in
; %APPDATA%\BambuOrcaStudio (see cmake/BambuOrcaIdentity.cmake).

!include "MUI2.nsh"

!ifndef INSTALL_PAYLOAD
  !error "Pass /DINSTALL_PAYLOAD=<install-dir> to makensis"
!endif
!ifndef OUTFILE
  !define OUTFILE "BambuOrca-Studio-Setup.exe"
!endif

Name "BambuOrca-Studio"
OutFile "${OUTFILE}"
Unicode True
InstallDir "$PROGRAMFILES64\BambuOrca-Studio"
InstallDirRegKey HKLM "Software\BambuOrca-Studio" "InstallDir"
RequestExecutionLevel admin

!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

Section "BambuOrca-Studio"
  SetOutPath "$INSTDIR"
  File /r "${INSTALL_PAYLOAD}\*.*"
  WriteRegStr HKLM "Software\BambuOrca-Studio" "InstallDir" "$INSTDIR"
  WriteUninstaller "$INSTDIR\Uninstall-BambuOrca-Studio.exe"
  CreateDirectory "$SMPROGRAMS\BambuOrca-Studio"
  CreateShortcut "$SMPROGRAMS\BambuOrca-Studio\BambuOrca-Studio.lnk" "$INSTDIR\BambuOrca-Studio.exe"
  CreateShortcut "$SMPROGRAMS\BambuOrca-Studio\Uninstall.lnk" "$INSTDIR\Uninstall-BambuOrca-Studio.exe"
SectionEnd

Section "Uninstall"
  RMDir /r "$INSTDIR"
  RMDir /r "$SMPROGRAMS\BambuOrca-Studio"
  DeleteRegKey HKLM "Software\BambuOrca-Studio"
SectionEnd
