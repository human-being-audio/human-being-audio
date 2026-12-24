Unicode true
; The All Plugins installer: one section per paid plug-in on the components page, each installing
; what windows.nsi installs for that product, in the same places and with the same uninstall entry,
; so a product's own installer and this one update and remove each other's copies. bundle.py nsis
; writes the sections ($%BUNDLE_SECTIONS%) from the bundle manifest; $%PAYLOADS%\<product> holds
; each signed payload. Silent: /S installs every plug-in, /S /PLUGINS=tract-form,cutline only those.
!include "MUI2.nsh"
!include "x64.nsh"

!include "LogicLib.nsh"
!include "Sections.nsh"
!include "FileFunc.nsh"
!include "WordFunc.nsh"
!include "StrFunc.nsh"
${StrLoc}

!define BUNDLE "$%BUNDLE_NAME%"
!define VERSION "$%BUNDLE_VERSION%"
!define PUBLISHER "$%PUBLISHER%"
!define UNINSTALL_ROOT "Software\Microsoft\Windows\CurrentVersion\Uninstall"

Var UninstProduct

Name "${PUBLISHER} ${BUNDLE}"
OutFile "$%GITHUB_WORKSPACE%\dist\$%WINDOWS_FILE%"
InstallDir "$PROGRAMFILES64\${PUBLISHER}"
RequestExecutionLevel admin
SetCompressor /SOLID lzma
VIProductVersion "${VERSION}.0"
VIAddVersionKey "ProductName" "${PUBLISHER} ${BUNDLE}"
VIAddVersionKey "CompanyName" "${PUBLISHER}"
VIAddVersionKey "FileDescription" "${PUBLISHER} ${BUNDLE} installer"
VIAddVersionKey "FileVersion" "${VERSION}"
VIAddVersionKey "LegalCopyright" "${PUBLISHER}"
!uninstfinalize 'pwsh -NoProfile -NonInteractive -File "$%GITHUB_WORKSPACE%\factory\release\sign-uninstaller.ps1" "%1"' = 0

!include "aax-install.nsh"
!insertmacro HbaAaxOwnership "un."

!macro InstallAax SLUG NAME
  SetRegView 64
  SetShellVarContext all
  !insertmacro HbaInstallAax "${NAME}" "$%PAYLOADS%\${SLUG}\AAX\${NAME}.aaxplugin"
!macroend

!define MUI_HEADERIMAGE
!define MUI_HEADERIMAGE_RIGHT
!define MUI_HEADERIMAGE_BITMAP "$%GITHUB_WORKSPACE%\design\studio\header.bmp"
!define MUI_WELCOMEFINISHPAGE_BITMAP "$%GITHUB_WORKSPACE%\design\studio\welcome.bmp"
BrandingText "${PUBLISHER}"
Caption "${BUNDLE} · ${PUBLISHER}"
UninstallCaption "$UninstProduct · ${PUBLISHER}"
!define MUI_WELCOMEPAGE_TITLE "${BUNDLE}"
!define MUI_WELCOMEPAGE_TEXT "${PUBLISHER}  /  ${VERSION}$\r$\n$\r$\nChoose the plug-ins to install on the next page. Each one installs its plug-ins and standalone app. Close your audio host before installing.$\r$\n$\r$\nThe plug-ins go into the $%BUNDLE_PLUGIN_FOLDERS%. The apps are available in the ${PUBLISHER} Start menu folder, and each plug-in can be removed on its own from Installed apps."
!define MUI_COMPONENTSPAGE_SMALLDESC
!define MUI_FINISHPAGE_LINK "${PUBLISHER}"
!define MUI_FINISHPAGE_LINK_LOCATION "$%WEBSITE%"
!insertmacro MUI_PAGE_WELCOME
; A page's custom function belongs to the page inserted right after it.
!define MUI_COMPONENTSPAGE_TEXT_TOP "Tick the plug-ins to install. Each comes as a plug-in and a standalone app."
!define MUI_PAGE_CUSTOMFUNCTION_LEAVE ComponentsLeave
!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!define MUI_UNCONFIRMPAGE_TEXT_TOP "Remove $UninstProduct and its plug-ins from this computer. Close your audio host before uninstalling."
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

; One product, as windows.nsi installs it, with the manual bundle.py manuals put in its payload. Its folder gets
; a copy of the one uninstaller.
!macro InstallProduct _SLUG _NAME _VERSION
  SetRegView 64
  SetShellVarContext all
  SetOutPath "$COMMONFILES64\VST3\${_NAME}.vst3"
  File /r "$%PAYLOADS%\${_SLUG}\VST3\${_NAME}.vst3\*"
  SetOutPath "$INSTDIR\${_NAME}"
  File "$%PAYLOADS%\${_SLUG}\Standalone\${_NAME}.exe"
  File "$%PAYLOADS%\${_SLUG}\LICENSE"
  File "$%GITHUB_WORKSPACE%\THIRD-PARTY-NOTICES.txt"
  File "$%PAYLOADS%\${_SLUG}\${_NAME} manual.html"
  ; Earlier versions installed the developer README.md here, which the manual replaces.
  Delete "$INSTDIR\${_NAME}\README.md"
  WriteUninstaller "$INSTDIR\${_NAME}\Uninstall.exe"
  CreateDirectory "$SMPROGRAMS\${PUBLISHER}"
  CreateShortcut "$SMPROGRAMS\${PUBLISHER}\${_NAME}.lnk" "$INSTDIR\${_NAME}\${_NAME}.exe"
  WriteRegStr HKLM "${UNINSTALL_ROOT}\HumanBeingAudio-${_SLUG}" "URLInfoAbout" "$%WEBSITE%"
  WriteRegStr HKLM "${UNINSTALL_ROOT}\HumanBeingAudio-${_SLUG}" "DisplayIcon" "$INSTDIR\${_NAME}\${_NAME}.exe"
  WriteRegStr HKLM "${UNINSTALL_ROOT}\HumanBeingAudio-${_SLUG}" "DisplayName" "${_NAME}"
  WriteRegStr HKLM "${UNINSTALL_ROOT}\HumanBeingAudio-${_SLUG}" "DisplayVersion" "${_VERSION}"
  WriteRegStr HKLM "${UNINSTALL_ROOT}\HumanBeingAudio-${_SLUG}" "Publisher" "${PUBLISHER}"
  WriteRegStr HKLM "${UNINSTALL_ROOT}\HumanBeingAudio-${_SLUG}" "UninstallString" '"$INSTDIR\${_NAME}\Uninstall.exe"'
  WriteRegStr HKLM "${UNINSTALL_ROOT}\HumanBeingAudio-${_SLUG}" "QuietUninstallString" '"$INSTDIR\${_NAME}\Uninstall.exe" /S'
  WriteRegDWORD HKLM "${UNINSTALL_ROOT}\HumanBeingAudio-${_SLUG}" "NoModify" 1
  WriteRegDWORD HKLM "${UNINSTALL_ROOT}\HumanBeingAudio-${_SLUG}" "NoRepair" 1
!macroend

; Run by the uninstaller copy in the product's folder ($INSTDIR), as windows.nsi's uninstaller.
!macro RemoveProduct _SLUG _NAME
  RMDir /r "$COMMONFILES64\VST3\${_NAME}.vst3"
  Delete "$INSTDIR\${_NAME}.exe"
  Delete "$INSTDIR\LICENSE"
  Delete "$INSTDIR\THIRD-PARTY-NOTICES.txt"
  Delete "$INSTDIR\${_NAME} manual.html"
  ; Earlier versions installed the developer README.md here.
  Delete "$INSTDIR\README.md"
  Delete "$INSTDIR\Uninstall.exe"
  RMDir "$INSTDIR"
  RMDir "$PROGRAMFILES64\${PUBLISHER}"
  Delete "$SMPROGRAMS\${PUBLISHER}\${_NAME}.lnk"
  RMDir "$SMPROGRAMS\${PUBLISHER}"
  DeleteRegKey HKLM "${UNINSTALL_ROOT}\HumanBeingAudio-${_SLUG}"
!macroend

; A plug-in's CLAP, for each plug-in whose release built one (bundle.py nsis reads that from the manifest).
!macro InstallClap _SLUG _NAME
  SetOutPath "$COMMONFILES64\CLAP"
  File "$%PAYLOADS%\${_SLUG}\CLAP\${_NAME}.clap"
!macroend
!macro RemoveClap _NAME
  Delete "$COMMONFILES64\CLAP\${_NAME}.clap"
!macroend

; A plug-in installed in a newer version, by its own installer or a later bundle, stays as it is: an older
; bundle rerun would otherwise put the older plug-in back. Its section is unticked, locked and named for the
; version that stays, so neither the components page nor /PLUGINS= can choose it.
!macro KeepNewer _SECTION _SLUG _NAME _VERSION
  ReadRegStr $R0 HKLM "${UNINSTALL_ROOT}\HumanBeingAudio-${_SLUG}" "DisplayVersion"
  ${If} $R0 != ""
    ${VersionCompare} $R0 "${_VERSION}" $R1
    ${If} $R1 == 1
      !insertmacro UnselectSection ${_SECTION}
      !insertmacro SetSectionFlag ${_SECTION} ${SF_RO}
      SectionSetText ${_SECTION} "${_NAME} (newer $R0 installed)"
    ${EndIf}
  ${EndIf}
!macroend

; The same for a copy a release under a former slug installed: only one under today's name is this plug-in's folder.
!macro KeepNewerFormer _SECTION _SLUG _NAME _VERSION
  ReadRegStr $R2 HKLM "${UNINSTALL_ROOT}\HumanBeingAudio-${_SLUG}" "DisplayName"
  ${If} $R2 == "${_NAME}"
    !insertmacro KeepNewer ${_SECTION} "${_SLUG}" "${_NAME}" "${_VERSION}"
  ${EndIf}
!macroend

!include "$%BUNDLE_SECTIONS%"

Function .onInit
  ${IfNot} ${RunningX64}
    MessageBox MB_OK "${BUNDLE} requires 64-bit Windows." /SD IDOK
    Abort
  ${EndIf}
  Call SelectFromCommandLine
  Call CountChosen
  ${If} $R9 == 0
    MessageBox MB_OK "/PLUGINS= names none of this bundle's plug-ins." /SD IDOK
    SetErrorLevel 2
    Abort
  ${EndIf}
  Call KeepNewerInstalled
  Call CountChosen
  ${If} $R9 == 0
    MessageBox MB_OK "Every plug-in chosen is already installed in a newer version, so there is nothing to install." /SD IDOK
    SetErrorLevel 0
    Abort
  ${EndIf}
FunctionEnd

Function ComponentsLeave
  Call CountChosen
  ${If} $R9 == 0
    MessageBox MB_OK|MB_ICONEXCLAMATION "Choose at least one plug-in to install."
    Abort
  ${EndIf}
FunctionEnd

Function un.onInit
  ${un.GetFileName} "$INSTDIR" $UninstProduct
  ${If} $UninstProduct == ""
    StrCpy $UninstProduct "${BUNDLE}"
  ${EndIf}
FunctionEnd

Section "Uninstall"
  SetRegView 64
  SetShellVarContext all
  Call un.RemoveFolder
SectionEnd
