Unicode true
!include "MUI2.nsh"
!include "x64.nsh"

!define NAME "$%NAME%"
!define VERSION "$%VERSION%"
!define UNINSTALL_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\HumanBeingAudio-$%PRODUCT%"

Name "${NAME}"
OutFile "$%GITHUB_WORKSPACE%\dist\$%WINDOWS_FILE%"
InstallDir "$PROGRAMFILES64\$%PUBLISHER%\${NAME}"
RequestExecutionLevel admin
SetCompressor /SOLID lzma
VIProductVersion "${VERSION}.0"
VIAddVersionKey "ProductName" "${NAME}"
VIAddVersionKey "CompanyName" "$%PUBLISHER%"
VIAddVersionKey "FileDescription" "${NAME} installer"
VIAddVersionKey "FileVersion" "${VERSION}"
VIAddVersionKey "LegalCopyright" "$%PUBLISHER%"
!uninstfinalize 'pwsh -NoProfile -NonInteractive -File "$%GITHUB_WORKSPACE%\factory\release\sign-uninstaller.ps1" "%1"' = 0

; A companion plug-in (studio.json's companions) installs its VST3 and CLAP beside the product's own. release.py
; nsis writes $%PLUGIN_COMPANIONS%: INSTALLS, MANUAL (the product's manual, written beside it), and the macros that
; install and remove each of the product's companions.
!macro InstallCompanion _NAME
  SetOutPath "$COMMONFILES64\VST3\${_NAME}.vst3"
  File /r "$%PAYLOAD%\VST3\${_NAME}.vst3\*"
  SetOutPath "$COMMONFILES64\CLAP"
  File "$%PAYLOAD%\CLAP\${_NAME}.clap"
!macroend
!macro RemoveCompanion _NAME
  RMDir /r "$COMMONFILES64\VST3\${_NAME}.vst3"
  Delete "$COMMONFILES64\CLAP\${_NAME}.clap"
!macroend
!include "$%PLUGIN_COMPANIONS%"

!define MUI_HEADERIMAGE
!define MUI_HEADERIMAGE_RIGHT
!define MUI_HEADERIMAGE_BITMAP "$%GITHUB_WORKSPACE%\design\studio\header.bmp"
!define MUI_WELCOMEFINISHPAGE_BITMAP "$%GITHUB_WORKSPACE%\design\studio\welcome.bmp"
BrandingText "$%PUBLISHER%"
Caption "${NAME} · $%PUBLISHER%"
!define MUI_WELCOMEPAGE_TITLE "${NAME}"
!define MUI_WELCOMEPAGE_TEXT "$%PUBLISHER%  /  ${VERSION}$\r$\n$\r$\nInstall ${INSTALLS}. Close your audio host before installing.$\r$\n$\r$\nPlug-ins go into the system VST3 and CLAP folders. The app is available in the $%PUBLISHER% Start menu folder."
!define MUI_FINISHPAGE_LINK "$%PUBLISHER%"
!define MUI_FINISHPAGE_LINK_LOCATION "$%WEBSITE%"
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

Function .onInit
  ${IfNot} ${RunningX64}
    MessageBox MB_OK "${NAME} requires 64-bit Windows." /SD IDOK
    Abort
  ${EndIf}
FunctionEnd

Section "Install"
  SetRegView 64
  SetShellVarContext all
  SetOutPath "$COMMONFILES64\VST3\${NAME}.vst3"
  File /r "$%PAYLOAD%\VST3\${NAME}.vst3\*"
  SetOutPath "$COMMONFILES64\CLAP"
  File "$%PAYLOAD%\CLAP\${NAME}.clap"
  !insertmacro InstallCompanions
  SetOutPath "$INSTDIR"
  File "$%PAYLOAD%\Standalone\${NAME}.exe"
  File "$%GITHUB_WORKSPACE%\products\$%PRODUCT%\LICENSE"
  File "${MANUAL}"
  ; Earlier versions installed the developer README.md here, which the manual replaces.
  Delete "$INSTDIR\README.md"
  WriteUninstaller "$INSTDIR\Uninstall.exe"
  CreateDirectory "$SMPROGRAMS\$%PUBLISHER%"
  CreateShortcut "$SMPROGRAMS\$%PUBLISHER%\${NAME}.lnk" "$INSTDIR\${NAME}.exe"
  WriteRegStr HKLM "${UNINSTALL_KEY}" "URLInfoAbout" "$%WEBSITE%"
  WriteRegStr HKLM "${UNINSTALL_KEY}" "DisplayIcon" "$INSTDIR\${NAME}.exe"
  WriteRegStr HKLM "${UNINSTALL_KEY}" "DisplayName" "${NAME}"
  WriteRegStr HKLM "${UNINSTALL_KEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKLM "${UNINSTALL_KEY}" "Publisher" "$%PUBLISHER%"
  WriteRegStr HKLM "${UNINSTALL_KEY}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
  WriteRegStr HKLM "${UNINSTALL_KEY}" "QuietUninstallString" '"$INSTDIR\Uninstall.exe" /S'
  WriteRegDWORD HKLM "${UNINSTALL_KEY}" "NoModify" 1
  WriteRegDWORD HKLM "${UNINSTALL_KEY}" "NoRepair" 1
SectionEnd

Section "Uninstall"
  SetRegView 64
  SetShellVarContext all
  RMDir /r "$COMMONFILES64\VST3\${NAME}.vst3"
  Delete "$COMMONFILES64\CLAP\${NAME}.clap"
  !insertmacro RemoveCompanions
  Delete "$INSTDIR\${NAME}.exe"
  Delete "$INSTDIR\LICENSE"
  Delete "$INSTDIR\${NAME} manual.html"
  ; Earlier versions installed the developer README.md here.
  Delete "$INSTDIR\README.md"
  Delete "$INSTDIR\Uninstall.exe"
  RMDir "$INSTDIR"
  RMDir "$PROGRAMFILES64\$%PUBLISHER%"
  Delete "$SMPROGRAMS\$%PUBLISHER%\${NAME}.lnk"
  RMDir "$SMPROGRAMS\$%PUBLISHER%"
  DeleteRegKey HKLM "${UNINSTALL_KEY}"
SectionEnd
