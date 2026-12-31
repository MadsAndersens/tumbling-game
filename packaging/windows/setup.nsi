; The Windows setup, made by packaging/pack.sh with NSIS (makensis):
;   makensis -DVERSION=0.3.1 "-DSTAGE=<folder with the program>" -DOUT=<setup file> setup.nsi
; Installs for the person who runs it, so Windows asks for no administrator.
;   /S        no windows
;   /UPDATE   started by the game to update itself: wait until it has closed, start it again after,
;             also when the update failed. Exit code 0 only if the new version is in place.
; The new version is unpacked beside the old one and swapped in by renaming, so a failure at any
; point leaves the old one working.
; Progress is in %APPDATA%\Open Power Tumbler. Neither the setup nor the uninstaller touches it.
Unicode true
SetCompressor /SOLID lzma
RequestExecutionLevel user
ManifestDPIAware true

!include MUI2.nsh
!include FileFunc.nsh
!include LogicLib.nsh
!include WinVer.nsh
!include x64.nsh

!define NAME "Open Power Tumbler"
!define EXE "${NAME}.exe"
!define UNINST "Software\Microsoft\Windows\CurrentVersion\Uninstall\OpenPowerTumbler"

Name "${NAME}"
OutFile "${OUT}"
InstallDir "$LOCALAPPDATA\Programs\${NAME}"
InstallDirRegKey HKCU "${UNINST}" "InstallLocation"
BrandingText "${NAME} ${VERSION}"

VIProductVersion "${VERSION}.0"
VIAddVersionKey "ProductName" "${NAME}"
VIAddVersionKey "FileDescription" "${NAME} setup"
VIAddVersionKey "FileVersion" "${VERSION}"
VIAddVersionKey "ProductVersion" "${VERSION}"
VIAddVersionKey "LegalCopyright" "GNU General Public License, version 3"

!define MUI_ICON "..\icon.ico"
!define MUI_UNICON "..\icon.ico"
!define MUI_WELCOMEFINISHPAGE_BITMAP "setup.bmp"
!define MUI_WELCOMEPAGE_TEXT "This installs ${NAME} ${VERSION}.$\r$\n$\r$\nIf you have an older version, it is replaced. Your progress stays.$\r$\n$\r$\nClick Install to start."
!define MUI_FINISHPAGE_RUN "$INSTDIR\${EXE}"
!define MUI_FINISHPAGE_RUN_TEXT "Play now"
!define MUI_FINISHPAGE_TEXT "${NAME} is in the Start menu and on your desktop."
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

Var Update
Var Running   ; 1: gave up waiting for the game to close

!macro RemoveGame DIR   ; only what the setup put there: a file of the player's own stays
  RMDir /r "${DIR}\data"
  Delete "${DIR}\${EXE}"
  Delete "${DIR}\Read me.txt"
  Delete "${DIR}\LICENSE.txt"
  Delete "${DIR}\THIRD_PARTY.txt"
  Delete "${DIR}\Uninstall.exe"
  RMDir "${DIR}"
!macroend

; Windows does not let anyone write to a program that is running.
!macro WaitUntilClosed UN
Function ${UN}WaitUntilClosed
  StrCpy $1 0
  ${Do}
    ${IfNot} ${FileExists} "$INSTDIR\${EXE}"
      Return
    ${EndIf}
    ClearErrors
    FileOpen $0 "$INSTDIR\${EXE}" a
    ${IfNot} ${Errors}
      FileClose $0
      Return
    ${EndIf}
    ${If} ${Silent}
      IntOp $1 $1 + 1
      ${If} $1 > 120
        StrCpy $Running 1
        SetErrorLevel 3
        Abort
      ${EndIf}
      Sleep 500
    ${Else}
      MessageBox MB_RETRYCANCEL|MB_ICONINFORMATION "${NAME} is running. Close the game, then click Retry." IDRETRY +2
      Abort "${NAME} was still running. Nothing was changed."
    ${EndIf}
  ${Loop}
FunctionEnd
!macroend
!insertmacro WaitUntilClosed ""
!insertmacro WaitUntilClosed "un."

Function .onInit
  ${IfNot} ${RunningX64}
  ${OrIfNot} ${AtLeastBuild} 18362
    MessageBox MB_OK|MB_ICONSTOP "${NAME} needs 64-bit Windows 10 (version 1903) or newer." /SD IDOK
    SetErrorLevel 2
    Quit
  ${EndIf}
  StrCpy $Update 0
  ${GetParameters} $0
  ClearErrors
  ${GetOptions} $0 "/UPDATE" $1
  ${IfNot} ${Errors}
    StrCpy $Update 1
  ${EndIf}
FunctionEnd

Function .onInstSuccess
  ${If} $Update = 1
    Exec '"$INSTDIR\${EXE}"'
  ${EndIf}
FunctionEnd

Function .onInstFailed
  SetOutPath "$TEMP"
  RMDir /r "$INSTDIR.new"
  ${If} $Update = 1
  ${AndIf} $Running != 1
  ${AndIf} ${FileExists} "$INSTDIR\${EXE}"
    Exec '"$INSTDIR\${EXE}"'
  ${EndIf}
FunctionEnd

Section
  ReadRegStr $2 HKCU "${UNINST}" "DisplayVersion"   ; empty: not installed yet
  RMDir /r "$INSTDIR.new"   ; left over if the last try was cut off
  ClearErrors
  SetOverwrite try
  SetOutPath "$INSTDIR.new"
  File /r "${STAGE}\*.*"
  WriteUninstaller "$INSTDIR.new\Uninstall.exe"
  ${If} ${Errors}
    MessageBox MB_OK|MB_ICONSTOP "Not all files could be written. Check that the disk is not full, then run the setup again." /SD IDOK
    SetErrorLevel 4
    Abort
  ${EndIf}

  SetOutPath "$TEMP"   ; a folder that is some program's working folder cannot be renamed
  Call WaitUntilClosed
  StrCpy $4 ""
  ${If} ${FileExists} "$INSTDIR\*.*"
    StrCpy $3 0
    ${Do}
      IntOp $3 $3 + 1
      StrCpy $4 "$INSTDIR.old$3"
    ${LoopWhile} ${FileExists} "$4\*.*"
    ClearErrors
    Rename "$INSTDIR" "$4"
    ${If} ${Errors}
      MessageBox MB_OK|MB_ICONSTOP "The old version could not be replaced: something is still using its folder. Close other windows and run the setup again." /SD IDOK
      SetErrorLevel 5
      Abort
    ${EndIf}
  ${EndIf}
  ClearErrors
  Rename "$INSTDIR.new" "$INSTDIR"
  ${If} ${Errors}
    ${If} $4 != ""
      Rename "$4" "$INSTDIR"
    ${EndIf}
    MessageBox MB_OK|MB_ICONSTOP "The new version could not be put in place. The old one is unchanged." /SD IDOK
    SetErrorLevel 6
    Abort
  ${EndIf}
  ${If} $4 != ""
    !insertmacro RemoveGame "$4"
  ${EndIf}
  SetOutPath "$INSTDIR"   ; the shortcuts start here

  CreateShortcut "$SMPROGRAMS\${NAME}.lnk" "$INSTDIR\${EXE}"
  ${If} $2 == ""   ; an icon the player has thrown away stays away
    CreateShortcut "$DESKTOP\${NAME}.lnk" "$INSTDIR\${EXE}"
  ${EndIf}

  WriteRegStr HKCU "${UNINST}" "DisplayName" "${NAME}"
  WriteRegStr HKCU "${UNINST}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKCU "${UNINST}" "DisplayIcon" "$INSTDIR\${EXE}"
  WriteRegStr HKCU "${UNINST}" "Publisher" "${NAME} project"
  WriteRegStr HKCU "${UNINST}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKCU "${UNINST}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
  WriteRegStr HKCU "${UNINST}" "QuietUninstallString" '"$INSTDIR\Uninstall.exe" /S'
  WriteRegDWORD HKCU "${UNINST}" "NoModify" 1
  WriteRegDWORD HKCU "${UNINST}" "NoRepair" 1
  ${GetSize} "$INSTDIR" "/S=0K" $0 $1 $3
  WriteRegDWORD HKCU "${UNINST}" "EstimatedSize" $0
SectionEnd

Section "Uninstall"
  Call un.WaitUntilClosed
  SetOutPath "$TEMP"
  !insertmacro RemoveGame "$INSTDIR"
  Delete "$SMPROGRAMS\${NAME}.lnk"
  Delete "$DESKTOP\${NAME}.lnk"
  DeleteRegKey HKCU "${UNINST}"
SectionEnd
