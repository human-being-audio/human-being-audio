; Private component. Never mix files from two different signed bundles.
Unicode true
!include "x64.nsh"
!include "FileFunc.nsh"
!include "LogicLib.nsh"
Name "$%AAX_NAME%"
OutFile "$%AAX_OUTPUT%"
RequestExecutionLevel admin
!define ROOT "$COMMONFILES64\Avid\Audio\Plug-Ins"
!define TARGET "${ROOT}\$%AAX_NAME%"
!define RECEIPT "${TARGET}.hba-installed"
!define AAX_INCOMING "${TARGET}.incoming"
!define OLD "${TARGET}.previous"

; Compare the entire installed tree with our receipt before moving or removing it.
; The current directory comes from SetOutPath, never a command-line argument.
Function Fingerprint
  StrCpy $3 "function Hash($$data) { [BitConverter]::ToString([Security.Cryptography.SHA256]::Create().ComputeHash($$data)).Replace('-', '') }; "
  StrCpy $3 "$3$$ErrorActionPreference = 'Stop'; $$entries = Get-ChildItem -Force -Recurse | Sort-Object FullName | ForEach-Object { "
  StrCpy $3 "$3if ($$_.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw 'link' }; $$_.FullName.Substring($$PWD.Path.Length); "
  StrCpy $3 "$3if (-not $$_.PSIsContainer) { Hash ([IO.File]::ReadAllBytes($$_.FullName)) } }; if (-not $$entries) { exit 1 }; "
  StrCpy $3 "$3[Console]::Write((Hash ([Text.Encoding]::UTF8.GetBytes(($$entries -join [char]0)))))"
  nsExec::ExecToStack '"$SYSDIR\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -NonInteractive -Command "$3"'
  Pop $0
  Pop $1
  SetOutPath "${ROOT}"
  StrCmp $0 "0" 0 error
  StrLen $0 $1
  StrCmp $0 64 0 error
  ClearErrors
  Return
error:
  SetErrors
FunctionEnd

Section
  ${IfNot} ${RunningX64}
    Goto failed
  ${EndIf}
  SetOutPath "${ROOT}"
  IfErrors failed
  ; Never reuse an interrupted transaction or replace an unrelated installation.
  IfFileExists "${AAX_INCOMING}" failed
  IfFileExists "${OLD}" failed
  IfFileExists "${RECEIPT}.new" failed
  IfFileExists "${TARGET}" 0 fresh
  IfFileExists "${RECEIPT}" 0 failed
  SetOutPath "${TARGET}"
  IfErrors failed
  Call Fingerprint
  IfErrors failed
  FileOpen $0 "${RECEIPT}" r
  IfErrors failed
  FileRead $0 $2
  FileClose $0
  StrCmp $1 $2 owned failed
fresh:
  IfFileExists "${RECEIPT}" failed
owned:
  ${GetParameters} $0
  ClearErrors
  ${GetOptions} $0 "/REMOVE" $1
  IfErrors install
  StrCmp $1 "" 0 failed
  IfFileExists "${RECEIPT}" 0 failed
  Rename "${TARGET}" "${OLD}"
  IfErrors failed
  Delete "${RECEIPT}"
  IfErrors restore
  Goto cleanup

install:
  ClearErrors
  SetOutPath "${AAX_INCOMING}"
  IfErrors failed
  File /r "$%AAX_SOURCE%\*"
  IfErrors extractFailed
  Call Fingerprint
  IfErrors discard
  FileOpen $0 "${RECEIPT}.new" w
  IfErrors discard
  FileWrite $0 $1
  FileClose $0
  IfErrors discard
  IfFileExists "${TARGET}" 0 first
  Rename "${TARGET}" "${OLD}"
  IfErrors discard
first:
  Rename "${AAX_INCOMING}" "${TARGET}"
  IfErrors restore
  System::Call 'kernel32::MoveFileExW(w "${RECEIPT}.new", w "${RECEIPT}", i 1) i.r0'
  StrCmp $0 0 rollback
  IfFileExists "${OLD}" cleanup done
rollback:
  Rename "${TARGET}" "${AAX_INCOMING}"
  IfErrors failed
restore:
  IfFileExists "${OLD}" 0 discard
  Rename "${OLD}" "${TARGET}"
extractFailed:
  SetOutPath "${ROOT}"
discard:
  Delete "${RECEIPT}.new"
  RMDir /r "${AAX_INCOMING}"
failed:
  SetErrorLevel 1
  Abort
cleanup:
  RMDir /r "${OLD}"
  IfErrors failed
done:
SectionEnd
