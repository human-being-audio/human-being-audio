; Private component for qualifying an AAX bundle on its own.
Unicode true
!include "x64.nsh"
!include "FileFunc.nsh"
!include "LogicLib.nsh"
!include "aax-install.nsh"
Name "$%AAX_NAME%"
OutFile "$%AAX_OUTPUT%"
RequestExecutionLevel admin

Section
  ${IfNot} ${RunningX64}
    SetErrorLevel 1
    Abort
  ${EndIf}
  SetRegView 64
  SetShellVarContext all
  ${GetParameters} $0
  ClearErrors
  ${GetOptions} $0 "/REMOVE" $1
  ${If} ${Errors}
    !insertmacro HbaInstallAax "$%AAX_PRODUCT_NAME%" "$%AAX_SOURCE%"
  ${ElseIf} $1 == ""
    StrCpy $R7 "$%AAX_NAME%"
    IfFileExists "${HBA_AAX_RECEIPT}" +3
      SetErrorLevel 1
      Abort
    Call HbaAaxRemove
  ${Else}
    SetErrorLevel 1
    Abort
  ${EndIf}
SectionEnd
