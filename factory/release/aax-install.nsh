!ifndef HBA_AAX_INSTALL_NSH
!define HBA_AAX_INSTALL_NSH
!define HBA_AAX_ROOT "$COMMONFILES64\Avid\Audio\Plug-Ins"
!define HBA_AAX_TARGET "${HBA_AAX_ROOT}\$R7"
!define HBA_AAX_RECEIPT "${HBA_AAX_TARGET}.hba-installed"
!define HBA_AAX_INCOMING "${HBA_AAX_TARGET}.incoming"
!define HBA_AAX_OLD "${HBA_AAX_TARGET}.previous"

!macro HbaAaxOwnership PREFIX
Function ${PREFIX}HbaAaxFingerprint
  StrCpy $3 "function Hash($$data) { [BitConverter]::ToString([Security.Cryptography.SHA256]::Create().ComputeHash($$data)).Replace('-', '') }; "
  StrCpy $3 "$3$$ErrorActionPreference = 'Stop'; $$entries = Get-ChildItem -Force -Recurse | Sort-Object FullName | ForEach-Object { "
  StrCpy $3 "$3if ($$_.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw 'link' }; $$_.FullName.Substring($$PWD.Path.Length); "
  StrCpy $3 "$3if (-not $$_.PSIsContainer) { Hash ([IO.File]::ReadAllBytes($$_.FullName)) } }; if (-not $$entries) { exit 1 }; "
  StrCpy $3 "$3[Console]::Write((Hash ([Text.Encoding]::UTF8.GetBytes(($$entries -join [char]0)))))"
  nsExec::ExecToStack '"$SYSDIR\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -NonInteractive -Command "$3"'
  Pop $0
  Pop $1
  SetOutPath "${HBA_AAX_ROOT}"
  StrCmp $0 "0" 0 error
  StrLen $0 $1
  StrCmp $0 64 0 error
  ClearErrors
  Return
error:
  SetErrors
FunctionEnd

Function ${PREFIX}HbaAaxCheck
  ClearErrors
  IfFileExists "${HBA_AAX_INCOMING}" failed
  IfFileExists "${HBA_AAX_OLD}" failed
  IfFileExists "${HBA_AAX_RECEIPT}.new" failed
  IfFileExists "${HBA_AAX_TARGET}" 0 fresh
  IfFileExists "${HBA_AAX_RECEIPT}" 0 failed
  SetOutPath "${HBA_AAX_TARGET}"
  IfErrors failed
  Call ${PREFIX}HbaAaxFingerprint
  IfErrors failed
  FileOpen $0 "${HBA_AAX_RECEIPT}" r
  IfErrors failed
  FileRead $0 $2
  FileClose $0
  StrCmp $1 $2 done failed
fresh:
  ; The bundle was deleted by hand. With nothing here to replace, the receipt it left vouches for nothing.
  Delete "${HBA_AAX_RECEIPT}"
  IfFileExists "${HBA_AAX_RECEIPT}" failed
done:
  ClearErrors
  Return
failed:
  SetErrorLevel 1
  Abort "Cannot verify the existing AAX installation: ${HBA_AAX_TARGET}"
FunctionEnd

Function ${PREFIX}HbaAaxRemove
  Call ${PREFIX}HbaAaxCheck
  IfFileExists "${HBA_AAX_TARGET}" 0 done
  Rename "${HBA_AAX_TARGET}" "${HBA_AAX_OLD}"
  IfErrors failed
  Delete "${HBA_AAX_RECEIPT}"
  IfErrors restore
  RMDir /r "${HBA_AAX_OLD}"
  IfErrors failed
done:
  Return
restore:
  Rename "${HBA_AAX_OLD}" "${HBA_AAX_TARGET}"
failed:
  SetErrorLevel 1
  Abort "Could not remove ${HBA_AAX_TARGET}"
FunctionEnd
!macroend

!insertmacro HbaAaxOwnership ""

Function HbaAaxCommit
  Call HbaAaxFingerprint
  IfErrors discard
  FileOpen $0 "${HBA_AAX_RECEIPT}.new" w
  IfErrors discard
  FileWrite $0 $1
  FileClose $0
  IfErrors discard
  IfFileExists "${HBA_AAX_TARGET}" 0 first
  Rename "${HBA_AAX_TARGET}" "${HBA_AAX_OLD}"
  IfErrors discard
first:
  Rename "${HBA_AAX_INCOMING}" "${HBA_AAX_TARGET}"
  IfErrors restore
  System::Call 'kernel32::MoveFileExW(w "${HBA_AAX_RECEIPT}.new", w "${HBA_AAX_RECEIPT}", i 1) i.r0'
  StrCmp $0 0 rollback
  IfFileExists "${HBA_AAX_OLD}" 0 done
  RMDir /r "${HBA_AAX_OLD}"
  IfErrors failed
done:
  Return
rollback:
  Rename "${HBA_AAX_TARGET}" "${HBA_AAX_INCOMING}"
  IfErrors failed
restore:
  IfFileExists "${HBA_AAX_OLD}" 0 discard
  Rename "${HBA_AAX_OLD}" "${HBA_AAX_TARGET}"
  IfErrors failed
discard:
  Delete "${HBA_AAX_RECEIPT}.new"
  RMDir /r "${HBA_AAX_INCOMING}"
failed:
  SetErrorLevel 1
  Abort "Could not install ${HBA_AAX_TARGET}"
FunctionEnd

!macro HbaInstallAax NAME SOURCE
  StrCpy $R7 "${NAME}.aaxplugin"
  Call HbaAaxCheck
  SetOutPath "${HBA_AAX_INCOMING}"
  ${IfNot} ${Errors}
    File /r "${SOURCE}\*"
  ${EndIf}
  ${If} ${Errors}
    SetOutPath "${HBA_AAX_ROOT}"
    RMDir /r "${HBA_AAX_INCOMING}"
    SetErrorLevel 1
    Abort "Could not stage ${HBA_AAX_TARGET}"
  ${EndIf}
  Call HbaAaxCommit
!macroend

!macro HbaRemoveAax NAME
  StrCpy $R7 "${NAME}.aaxplugin"
  Call un.HbaAaxRemove
!macroend
!endif
