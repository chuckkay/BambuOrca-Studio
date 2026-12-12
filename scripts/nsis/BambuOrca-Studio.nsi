; UNUSED: BambuOrca-Studio ships as a portable ZIP only; CI no longer builds this installer.
; Kept for reference.
;
; Side-by-side installer. Installs under Program Files\BambuOrca-Studio and does not
; replace a stock Bambu Studio installation. User config stays in
; %APPDATA%\BambuOrcaStudio (see cmake/BambuOrcaIdentity.cmake).
;
; The in-app updater (src/slic3r/GUI/BambuOrcaUpdater.cpp) runs this installer with
; /D=<folder of the running BambuOrca-Studio.exe> so it updates that copy in place.
;
; makensis defines (passed by .github/workflows/windows-build.yml):
;   INSTALL_PAYLOAD  cmake --install folder (required)
;   UNINSTALL_LIST   .nsh with one Delete / RMDir line per payload file and folder (required)
;   OUTFILE          output Setup.exe path
;   APP_VERSION      BambuOrca-Studio version from bambuorca_version.inc

!include "MUI2.nsh"
!include "FileFunc.nsh"

!ifndef INSTALL_PAYLOAD
  !error "Pass /DINSTALL_PAYLOAD=<install-dir> to makensis"
!endif
!ifndef UNINSTALL_LIST
  !error "Pass /DUNINSTALL_LIST=<file.nsh> to makensis (the uninstaller only removes the files listed there)"
!endif
!ifndef OUTFILE
  !define OUTFILE "BambuOrca-Studio-Setup.exe"
!endif
!ifndef APP_VERSION
  !define APP_VERSION "0.0.0"
!endif

!define APP_NAME "BambuOrca-Studio"
!define APP_EXE "BambuOrca-Studio.exe"
!define UNINSTALLER "Uninstall-BambuOrca-Studio.exe"
!define APP_REG_KEY "Software\BambuOrca-Studio"
!define UNINST_REG_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\BambuOrca-Studio"

Name "${APP_NAME} ${APP_VERSION}"
OutFile "${OUTFILE}"
Unicode True
InstallDir "$PROGRAMFILES64\BambuOrca-Studio"
InstallDirRegKey HKLM "${APP_REG_KEY}" "InstallDir"
RequestExecutionLevel admin

!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

Section "BambuOrca-Studio"
  SetShellVarContext all
  SetOutPath "$INSTDIR"
  File /r "${INSTALL_PAYLOAD}\*.*"
  WriteRegStr HKLM "${APP_REG_KEY}" "InstallDir" "$INSTDIR"
  WriteRegStr HKLM "${APP_REG_KEY}" "Version" "${APP_VERSION}"
  WriteUninstaller "$INSTDIR\${UNINSTALLER}"

  CreateDirectory "$SMPROGRAMS\BambuOrca-Studio"
  CreateShortcut "$SMPROGRAMS\BambuOrca-Studio\BambuOrca-Studio.lnk" "$INSTDIR\${APP_EXE}"
  CreateShortcut "$SMPROGRAMS\BambuOrca-Studio\Uninstall.lnk" "$INSTDIR\${UNINSTALLER}"

  ; Windows Settings > Apps / Add or Remove Programs entry.
  WriteRegStr HKLM "${UNINST_REG_KEY}" "DisplayName" "${APP_NAME}"
  WriteRegStr HKLM "${UNINST_REG_KEY}" "DisplayVersion" "${APP_VERSION}"
  WriteRegStr HKLM "${UNINST_REG_KEY}" "Publisher" "chuckkay/BambuOrca-Studio"
  WriteRegStr HKLM "${UNINST_REG_KEY}" "URLInfoAbout" "https://github.com/chuckkay/BambuOrca-Studio"
  WriteRegStr HKLM "${UNINST_REG_KEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKLM "${UNINST_REG_KEY}" "DisplayIcon" "$INSTDIR\${APP_EXE},0"
  WriteRegStr HKLM "${UNINST_REG_KEY}" "UninstallString" '"$INSTDIR\${UNINSTALLER}"'
  WriteRegStr HKLM "${UNINST_REG_KEY}" "QuietUninstallString" '"$INSTDIR\${UNINSTALLER}" /S'
  WriteRegDWORD HKLM "${UNINST_REG_KEY}" "NoModify" 1
  WriteRegDWORD HKLM "${UNINST_REG_KEY}" "NoRepair" 1
  ${GetSize} "$INSTDIR" "/S=0K" $0 $1 $2
  IntFmt $0 "0x%08X" $0
  WriteRegDWORD HKLM "${UNINST_REG_KEY}" "EstimatedSize" "$0"
SectionEnd

Section "Uninstall"
  SetShellVarContext all
  ; Remove only what this installer put there (generated list, deepest folders
  ; last), never the whole folder: $INSTDIR can be a folder the user also keeps
  ; other files in (for example a portable copy updated in place).
!include "${UNINSTALL_LIST}"
  Delete "$INSTDIR\${UNINSTALLER}"
  ; Removed only if it is now empty.
  RMDir "$INSTDIR"

  Delete "$SMPROGRAMS\BambuOrca-Studio\BambuOrca-Studio.lnk"
  Delete "$SMPROGRAMS\BambuOrca-Studio\Uninstall.lnk"
  RMDir "$SMPROGRAMS\BambuOrca-Studio"

  DeleteRegKey HKLM "${UNINST_REG_KEY}"
  DeleteRegKey HKLM "${APP_REG_KEY}"
SectionEnd
