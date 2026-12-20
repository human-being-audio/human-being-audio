; Private AAX component, built only from a verified staging copy by aax.py.
Unicode true
!include "x64.nsh"
Name "$%AAX_NAME%"
OutFile "$%AAX_OUTPUT%"
RequestExecutionLevel admin
Section
  ${IfNot} ${RunningX64}
    SetErrorLevel 1
    Abort
  ${EndIf}
  SetOutPath "$COMMONFILES64\Avid\Audio\Plug-Ins\$%AAX_NAME%"
  File /r "$%AAX_SOURCE%\*"
SectionEnd
