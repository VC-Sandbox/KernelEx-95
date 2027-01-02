  !define _VERSION '4.5.2'
  !define _VERSION_CODE 0x04050078
  
  !ifndef _DEBUG
    !define FLAVOUR 'Release'
    !define VERSION '${_VERSION}'
  !else
    !define FLAVOUR 'Debug'
    !define VERSION '${_VERSION} Debug'
  !endif

;--------------------------------
;Compressor (must come before any code, including the included functions)

  SetCompressor /SOLID lzma

;--------------------------------
;Includes

  !include "MUI2.nsh"
  !include "WinVer.nsh"
  !include "UpdateDLL.nsh"
  !include "nsDialogs.nsh"
  !include "WordFunc.nsh"
  !insertmacro VersionCompare

;--------------------------------
;General

  ;Name and file
  Name "KernelEx 95"
  Caption "KernelEx 95 ${VERSION} Setup"
  OutFile "KernelEx-dev.exe"

  ;Default installation folder
  InstallDir "$WINDIR\KernelEx"

  ;Get installation folder from registry if available
  InstallDirRegKey HKLM "Software\KernelEx" "InstallDir"

;--------------------------------
;Variables

  Var ENABLEBUTTON
  Var WARNING_TEXT
  Var SSEBUTTON
  Var StartMenuFolder
  Var UPD95_FILE
  Var UPD95_COUNT

;--------------------------------
;Interface Settings

  !define MUI_ABORTWARNING
;  !define MUI_FINISHPAGE_NOAUTOCLOSE
;  !define MUI_UNFINISHPAGE_NOAUTOCLOSE

;--------------------------------
;Pages

  !insertmacro MUI_PAGE_WELCOME
  !insertmacro MUI_PAGE_LICENSE "License.txt"

  ;Start Menu Folder Page Configuration
  !define MUI_STARTMENUPAGE_REGISTRY_ROOT "HKLM" 
  !define MUI_STARTMENUPAGE_REGISTRY_KEY "Software\KernelEx" 
  !define MUI_STARTMENUPAGE_REGISTRY_VALUENAME "SMDir"
  !insertmacro MUI_PAGE_STARTMENU Application $StartMenuFolder

  !insertmacro MUI_PAGE_INSTFILES
  Page custom PageDefConfig PageLeaveDefConfig
  Page custom PageUpdates95
  !insertmacro MUI_PAGE_FINISH

  !insertmacro MUI_UNPAGE_WELCOME
  !insertmacro MUI_UNPAGE_CONFIRM
  !insertmacro MUI_UNPAGE_INSTFILES
  !insertmacro MUI_UNPAGE_FINISH

;--------------------------------
;Languages

  !insertmacro MUI_LANGUAGE "English"
  
  ;Microsoft removed unicows.exe from its download center: the Internet Archive's copy of Microsoft's address ("id_" = the
  ;file as it was), over http because Windows 95 has no current https. MSLU_SHA1 = SHA-1 of that file (the one Legacy
  ;Update's page lists, 6bbbe7e68b3630c5e6c73bdf6b9d7806ef079104) as five little-endian DWORDs, checked before it runs
  !ifndef URL_PRODUCT
    !define URL_PRODUCT "http://web.archive.org/web/20050930101647id_/https://download.microsoft.com/download/b/7/5/b75eace3-00e2-4aa0-9a6f-0b6882c71642/unicows.exe"
  !endif
  !ifndef MSLU_SHA1
    !define MSLU_SHA1 "e6e7bb6bc530368bdf3bc7e606789d6b049107ef"
  !endif
  !define URL_MANUAL "https://legacyupdate.net/download-center/download/4237"

  LangString DESC_SHORTPRODUCT ${LANG_ENGLISH} "Microsoft Layer for Unicode"
  LangString DESC_LONGPRODUCT ${LANG_ENGLISH} "Microsoft Layer for Unicode on Windows 95, 98, and Me Systems, 1.1.3790.0"
  LangString DESC_PRODUCT_DECISION ${LANG_ENGLISH} "KernelEx 95 needs a Microsoft file that is missing here:$\n\
    UNICOWS.DLL 1.1.3790.0 ($(DESC_SHORTPRODUCT)).$\n$\n\
    Setup can download it from the Internet Archive (about 260 KB,$\n\
    needs a network connection).$\n$\nDownload it now?"
  LangString DESC_PRODUCT_MANUAL ${LANG_ENGLISH} "Setup has stopped and changed nothing. To get UNICOWS.DLL yourself:$\n$\n\
    1. On a computer with a current browser, open$\n     ${URL_MANUAL}$\n     \
    (or search legacyupdate.net for $\"Microsoft Layer for Unicode$\")$\n\
    2. Download UNICOWS.EXE.$\n\
    3. Put it in the same folder as this setup program. If setup is on a$\n\
         CD, copy setup to a folder on the hard disk first.$\n\
    4. Start setup again."
  LangString SEC_PRODUCT ${LANG_ENGLISH} "$(DESC_SHORTPRODUCT) "
  LangString DESC_INSTALLING ${LANG_ENGLISH} "Installing"
  LangString DESC_DOWNLOADING1 ${LANG_ENGLISH} "Downloading"
  LangString DESC_DOWNLOADFAILED ${LANG_ENGLISH} "Download failed:"
  LangString DESC_SETTINGS_PRESERVE ${LANG_ENGLISH} "Do you want to preserve custom settings?"

;--------------------------------
;Functions

Function PageDefConfig

  nsDialogs::Create /NOUNLOAD 1018
  Pop $0

  !insertmacro MUI_HEADER_TEXT "Default configuration" "Choose default configuration of KernelEx 95."
  nsDialogs::CreateItem /NOUNLOAD STATIC ${WS_VISIBLE}|${WS_CHILD}|${WS_CLIPSIBLINGS} 0 0 0 100% 40 "You can choose default KernelEx 95 configuration here. This configuration will be used for all applications for which no other configuration is specified."
  Pop $R0
  
  nsDialogs::CreateItem /NOUNLOAD BUTTON ${BS_AUTORADIOBUTTON}|${BS_VCENTER}|${BS_MULTILINE}|${WS_VISIBLE}|${WS_CHILD}|${WS_CLIPSIBLINGS}|${WS_GROUP}|${WS_TABSTOP} 0 10 75 100% 30 "Enable KernelEx 95 extensions for all applications (recommended)"
  Pop $ENABLEBUTTON
  ${NSD_OnClick} $ENABLEBUTTON ToggleWarning
  
  nsDialogs::CreateItem /NOUNLOAD BUTTON ${BS_AUTORADIOBUTTON}|${BS_TOP}|${BS_MULTILINE}|${WS_VISIBLE}|${WS_CHILD}|${WS_CLIPSIBLINGS} 0 10 105 100% 30 "Disable KernelEx 95 extensions"
  Pop $R0
  ${NSD_OnClick} $R0 ToggleWarning
  
  nsDialogs::CreateItem /NOUNLOAD STATIC ${WS_CHILD}|${WS_CLIPSIBLINGS} 0 0 175 100% 40 "If you choose to disable KernelEx 95 extensions, programs you run won't get extended API functions by default. You will have to enable KernelEx 95 extensions individually for applications which require newer Windows versions. This choice is better if you're paranoid."
  Pop $WARNING_TEXT

  SendMessage $ENABLEBUTTON ${BM_SETCHECK} 1 0

  ;Windows 95 only: SSE95.VXD gives the programs KernelEx runs SSE; the box (off unless chosen, kept on an upgrade) gives
  ;it to every program. The install section has written both values already (a silent setup has no pages).
  ${If} ${IsWin95}
    nsDialogs::CreateItem /NOUNLOAD BUTTON ${BS_AUTOCHECKBOX}|${BS_MULTILINE}|${WS_VISIBLE}|${WS_CHILD}|${WS_CLIPSIBLINGS}|${WS_GROUP}|${WS_TABSTOP} 0 10 140 100% 30 "Windows 95: let programs without KernelEx 95 use SSE too (no effect on processors without SSE)"
    Pop $SSEBUTTON
    ReadRegDWORD $R0 HKLM "System\CurrentControlSet\Services\VxD\SSE95" "AllPrograms"
    ${If} $R0 == 1
      SendMessage $SSEBUTTON ${BM_SETCHECK} 1 0
    ${EndIf}
  ${EndIf}

  nsDialogs::Show

FunctionEnd

Function PageLeaveDefConfig

  SendMessage $ENABLEBUTTON ${BM_GETCHECK} 0 0 $R0
  ${If} $R0 == 1
	WriteRegDWORD HKLM "Software\KernelEx" "DisableExtensions" 0
  ${Else}
	WriteRegDWORD HKLM "Software\KernelEx" "DisableExtensions" 1
  ${EndIf}

  ${If} ${IsWin95}
    SendMessage $SSEBUTTON ${BM_GETCHECK} 0 0 $R0
    WriteRegDWORD HKLM "System\CurrentControlSet\Services\VxD\SSE95" "AllPrograms" $R0
  ${EndIf}

FunctionEnd

Function ToggleWarning

	Pop $R0
	${If} $R0 == $ENABLEBUTTON
		ShowWindow $WARNING_TEXT ${SW_HIDE}
	${Else}
		ShowWindow $WARNING_TEXT ${SW_SHOW}
	${EndIf}

FunctionEnd

;--------------------------------
;Windows 95 only: which of Microsoft's free updates for Windows 95 are missing. KernelEx 95 makes Windows 95 do
;what Windows 98 SE does, but parts of that are Microsoft components KernelEx must not include: these come from
;Microsoft's own updates for Windows 95 (the "Route A" set, see WIN95.md). The check never blocks and downloads
;nothing; it lists every update in install order with a mark - [X] installed (with the version found) or [ ] missing -
;on a setup page and in $INSTDIR\UPDATES95.TXT (silent setup: only the file and the details log).

;K95_ADD text: one missing update. The list goes to a file line by line ($PLUGINSDIR\upd95.txt): with nearly
;everything missing (a plain Windows 95) it is longer than an NSIS variable can hold (NSIS_MAX_STRLEN 1024)
!macro K95_ADD TEXT
  FileWrite $UPD95_FILE "[  ]  ${TEXT}  - missing$\r$\n"
  IntOp $UPD95_COUNT $UPD95_COUNT + 1
!macroend

;K95_HAVE text found: one installed update ("found" is the version or what was found)
!macro K95_HAVE TEXT FOUND
  FileWrite $UPD95_FILE "[X]  ${TEXT}  - installed${FOUND}$\r$\n"
!macroend

;K95_NEEDFILE file major minor build text: [ ] when the file has no version resource or an older one, else [X] with
;the version found
!macro K95_NEEDFILE FILE MAJ MIN BLD TEXT
  ClearErrors
  GetDllVersion "${FILE}" $R0 $R1
  StrCpy $R5 0
  ${If} ${Errors}
    StrCpy $R5 1
  ${Else}
    IntOp $R2 $R0 / 0x00010000
    IntOp $R3 $R0 & 0x0000FFFF
    IntOp $R4 $R1 / 0x00010000
    ${If} $R2 < ${MAJ}
      StrCpy $R5 1
    ${ElseIf} $R2 == ${MAJ}
      ${If} $R3 < ${MIN}
        StrCpy $R5 1
      ${ElseIf} $R3 == ${MIN}
      ${AndIf} $R4 < ${BLD}
        StrCpy $R5 1
      ${EndIf}
    ${EndIf}
  ${EndIf}
  ${If} $R5 == 1
    !insertmacro K95_ADD "${TEXT}"
  ${Else}
    IntOp $R0 $R1 & 0x0000FFFF
    !insertmacro K95_HAVE "${TEXT}" " ($R2.$R3.$R4.$R0)"
  ${EndIf}
!macroend

Function K95CheckUpdates
  Push $R0
  Push $R1
  Push $R2
  Push $R3
  Push $R4
  Push $R5
  StrCpy $UPD95_COUNT 0
  InitPluginsDir
  ClearErrors
  FileOpen $UPD95_FILE "$PLUGINSDIR\upd95.txt" w
  ;1. DCOM: COM/OLE for 32-bit programs (needed by everything below)
  !insertmacro K95_NEEDFILE "$SYSDIR\ole32.dll" 4 71 3328 "DCOM95 1.3 (dcom95.exe) - OLE32.DLL 4.71.3328"
  ;2. Internet Explorer 5.5 SP2: SHDOCVW, COMCTL32 5.81, CRYPT32, HTML Help 1.32, WinInet, ...
  !insertmacro K95_NEEDFILE "$SYSDIR\shdocvw.dll" 5 50 4807 "Internet Explorer 5.5 SP2 (ie5setup.exe) - SHDOCVW.DLL 5.50.4807"
  !insertmacro K95_NEEDFILE "$SYSDIR\comctl32.dll" 5 81 0 "Internet Explorer 5.5 SP2 - COMCTL32.DLL 5.81 (common controls)"
  !insertmacro K95_NEEDFILE "$SYSDIR\crypt32.dll" 5 131 0 "Internet Explorer 5.5 SP2 - CRYPT32.DLL 5.131 (certificates)"
  !insertmacro K95_NEEDFILE "$SYSDIR\hhctrl.ocx" 4 74 0 "Internet Explorer 5.5 SP2 or HTML Help 1.32 (hhupd.exe) - HHCTRL.OCX 4.74"
  ;3. Windows Sockets 2 (OSR2 lacks WS2_32.DLL); after IE, whose setup cannot replace the write-protected MSVCRT.DLL Sockets 2 leaves
  !insertmacro K95_NEEDFILE "$SYSDIR\ws2_32.dll" 4 10 0 "Windows Sockets 2 update for Windows 95 (W95ws2setup.exe) - WS2_32.DLL"
  ;4. Windows Installer 2.0
  !insertmacro K95_NEEDFILE "$SYSDIR\msi.dll" 2 0 2600 "Windows Installer 2.0 for Windows 95/98/Me (InstMsiA.exe) - MSI.DLL 2.0.2600"
  ;5-6. runtimes Windows 98 SE has (VB 5, VC 6: MFC42, MSVCRT)
  !insertmacro K95_NEEDFILE "$SYSDIR\msvbvm50.dll" 5 1 0 "Visual Basic 5.0 run-time (msvbvm50.exe) - MSVBVM50.DLL"
  !insertmacro K95_NEEDFILE "$SYSDIR\mfc42.dll" 6 0 8447 "Visual C++ 6.0 run-time (vcredist.exe) - MFC42.DLL 6.0"
  !insertmacro K95_NEEDFILE "$SYSDIR\msvcrt.dll" 6 0 8397 "Visual C++ 6.0 run-time (vcredist.exe) - MSVCRT.DLL 6.0"
  ;9-10. Jet 4.0 and MDAC (data access)
  !insertmacro K95_NEEDFILE "$SYSDIR\msjet40.dll" 4 0 0 "Jet 4.0 SP8 (Jet40SP8_9xNT.exe) - MSJET40.DLL"
  !insertmacro K95_NEEDFILE "$COMMONFILES\System\ado\msado15.dll" 2 60 0 "Microsoft Data Access Components 2.6 SP2 (mdac_typ.exe) - ADO, ODBC"
  ;11. DirectX: 8.0a is the last DirectX for Windows 95
  ReadRegStr $R0 HKLM "Software\Microsoft\DirectX" "Version"
  StrCpy $R5 0
  ${If} $R0 == ""
    StrCpy $R5 1
  ${Else}
    ${VersionCompare} $R0 "4.08.00.0400" $R1
    ${If} $R1 == 2
      StrCpy $R5 1
    ${EndIf}
  ${EndIf}
  ${If} $R5 == 1
    !insertmacro K95_ADD "DirectX 8.0a (the last DirectX for Windows 95) - this system: $R0"
  ${Else}
    !insertmacro K95_HAVE "DirectX 8.0a (the last DirectX for Windows 95)" " ($R0)"
  ${EndIf}
  ;components Windows 98 SE has that the set above does not bring (versions: Windows 98 SE's own)
  !insertmacro K95_NEEDFILE "$SYSDIR\tapi32.dll" 4 10 0 "TAPI 2.1 for Windows 95 (tapi2195.exe) - TAPI32.DLL 2.1"
  !insertmacro K95_NEEDFILE "$SYSDIR\rasapi32.dll" 4 10 0 "Dial-Up Networking 1.4 upgrade for Windows 95 (msdun14.exe) - RASAPI32.DLL"
  !insertmacro K95_NEEDFILE "$SYSDIR\wbem\wbemcore.dll" 1 10 0 "WMI Core 1.5 for Windows 95/98/NT 4.0 (wmi9x.exe) - Windows Management Instrumentation"
  ;USER 4.01.0971 for Windows 95: WinEvents (SetWinEventHook, NotifyWinEvent), which 95's own 4.00.0950 does not have
  !insertmacro K95_NEEDFILE "$SYSDIR\user32.dll" 4 1 0 "Active Accessibility 1.2.3 for Windows 95 (msaardk.exe) - USER32.DLL 4.01 (window events for screen readers and automation)"
  ;fonts and national language data from the Windows 95 CD and the euro update (KernelEx converts the code pages
  ;itself for the programs it runs; the fonts are Microsoft's)
  ${IfNot} ${FileExists} "$SYSDIR\CP_1251.NLS"
    !insertmacro K95_ADD "Multilanguage Support from the Windows 95 CD (Control Panel, Add/Remove Programs, Windows Setup) - Central European, Cyrillic and Greek fonts"
  ${Else}
    !insertmacro K95_HAVE "Multilanguage Support from the Windows 95 CD - Central European, Cyrillic and Greek fonts" ""
  ${EndIf}
  ;95's own ARIAL.TTF (65,412 bytes, 1996) has no euro sign; the euro update's has 154,600 bytes, 98 SE's 273,020
  StrCpy $R5 0
  ClearErrors
  FileOpen $R0 "$FONTS\ARIAL.TTF" r
  ${IfNot} ${Errors}
    FileSeek $R0 0 END $R1
    FileClose $R0
    ${If} $R1 < 100000
      StrCpy $R5 1
    ${EndIf}
  ${EndIf}
  ${If} $R5 == 1
    !insertmacro K95_ADD "Microsoft's euro currency update for Windows 95 - fonts with the euro sign (ARIAL.TTF has none)"
  ${Else}
    !insertmacro K95_HAVE "Microsoft's euro currency update for Windows 95 - fonts with the euro sign" ""
  ${EndIf}
  ;Tahoma and Verdana: Windows 98 SE has both, Windows 95 has neither (also not with the updates above). KernelEx
  ;must not add or substitute fonts (a font is visible to every program on Windows 95); Microsoft gave both away
  ${IfNot} ${FileExists} "$FONTS\TAHOMA.TTF"
    !insertmacro K95_ADD "Tahoma font (Microsoft; Windows 98 SE has it, Windows 95 and its updates do not)"
  ${Else}
    !insertmacro K95_HAVE "Tahoma font (Microsoft; Windows 98 SE has it, Windows 95 and its updates do not)" ""
  ${EndIf}
  ${IfNot} ${FileExists} "$FONTS\VERDANA.TTF"
    !insertmacro K95_ADD "Verdana font (Microsoft's Core fonts for the Web: verdan32.exe)"
  ${Else}
    !insertmacro K95_HAVE "Verdana font (Microsoft's Core fonts for the Web: verdan32.exe)" ""
  ${EndIf}
  ${IfNot} ${FileExists} "$SYSDIR\unicows.dll"
    !insertmacro K95_ADD "Microsoft Layer for Unicode (unicows.exe) - UNICOWS.DLL"
  ${Else}
    !insertmacro K95_HAVE "Microsoft Layer for Unicode (unicows.exe) - UNICOWS.DLL" ""
  ${EndIf}
  FileClose $UPD95_FILE
  Pop $R5
  Pop $R4
  Pop $R3
  Pop $R2
  Pop $R1
  Pop $R0
FunctionEnd

;the list as a file (also in silent mode) and in the details log
Function K95LogUpdates
  Push $R0
  Push $R1
  Push $R2
  Call K95CheckUpdates
  ClearErrors
  FileOpen $R0 "$INSTDIR\UPDATES95.TXT" w
  ${If} ${Errors}
    StrCpy $R0 ""
  ${Else}
    FileWrite $R0 "KernelEx 95 ${VERSION}: Microsoft's free updates for Windows 95 for what Windows 98 SE can do$\r$\n"
    FileWrite $R0 "[X] = installed, [  ] = missing ($UPD95_COUNT missing). Install the missing ones in this order;$\r$\n"
    FileWrite $R0 "KernelEx 95 works without them, programs that need them do not.$\r$\n$\r$\n"
  ${EndIf}
  DetailPrint "Microsoft updates for Windows 95 missing: $UPD95_COUNT (checklist: $INSTDIR\UPDATES95.TXT)"
  ;each line into the file and the details log (silent setup too)
  ClearErrors
  FileOpen $R1 "$PLUGINSDIR\upd95.txt" r
  ${IfNot} ${Errors}
    ${Do}
      ClearErrors
      FileRead $R1 $R2
      ${If} ${Errors}
        ${ExitDo}
      ${EndIf}
      ${If} $R0 != ""
        FileWrite $R0 $R2
      ${EndIf}
      StrCpy $R2 $R2 -2
      DetailPrint "  $R2"
    ${Loop}
    FileClose $R1
  ${EndIf}
  ${If} $R0 != ""
    FileClose $R0
  ${EndIf}
  Pop $R2
  Pop $R1
  Pop $R0
FunctionEnd

Function PageUpdates95
  ${IfNot} ${IsWin95}
    Abort
  ${EndIf}
  Call K95CheckUpdates
  nsDialogs::Create /NOUNLOAD 1018
  Pop $0
  !insertmacro MUI_HEADER_TEXT "Microsoft updates for Windows 95" "[X] installed, [  ] missing: $UPD95_COUNT missing on this computer."
  nsDialogs::CreateItem /NOUNLOAD STATIC ${WS_VISIBLE}|${WS_CHILD}|${WS_CLIPSIBLINGS} 0 0 0 100% 52 "Parts of what Windows 98 SE has come from Microsoft's free updates for Windows 95, which KernelEx 95 does not include. [X] = installed (version found), [  ] = missing: install the missing ones in this order. This list is also saved as UPDATES95.TXT in the KernelEx folder."
  Pop $R0
  nsDialogs::CreateItem /NOUNLOAD EDIT ${WS_VISIBLE}|${WS_CHILD}|${WS_CLIPSIBLINGS}|${WS_VSCROLL}|${ES_MULTILINE}|${ES_AUTOVSCROLL} ${WS_EX_CLIENTEDGE} 0 56 100% -56 ""
  Pop $R0
  ;the list line by line (EM_REPLACESEL appends at the caret), then read-only
  ClearErrors
  FileOpen $R1 "$PLUGINSDIR\upd95.txt" r
  ${IfNot} ${Errors}
    ${Do}
      ClearErrors
      FileRead $R1 $R2
      ${If} ${Errors}
        ${ExitDo}
      ${EndIf}
      SendMessage $R0 ${EM_REPLACESEL} 0 "STR:$R2"
    ${Loop}
    FileClose $R1
  ${EndIf}
  SendMessage $R0 ${EM_SETREADONLY} 1 0
  SendMessage $R0 ${EM_SETSEL} 0 0
  SendMessage $R0 ${EM_SCROLLCARET} 0 0
  nsDialogs::Show
FunctionEnd

;--------------------------------
;Windows 95: the DLLs Windows 98 SE has and Windows 95 lacks (aux95), loaded by KernelEx from its folder for
;the names under KnownDLLs95 while the system has no DLL of that name

!macro AUX95_INSTALL FILE NAME
  GetTempFileName $0 "$INSTDIR"
  File /oname=$0 "aux95\${FILE}"
  Delete "$INSTDIR\${FILE}"
  Rename /REBOOTOK $0 "$INSTDIR\${FILE}"
  WriteRegStr HKLM "Software\KernelEx\KnownDLLs95" "${NAME}" "${NAME}.DLL"
!macroend

!macro AUX95_UNINSTALL FILE NAME
  Delete /REBOOTOK "$INSTDIR\${FILE}"
  DeleteRegValue HKLM "Software\KernelEx\KnownDLLs95" "${NAME}"
!macroend

;--------------------------------
;Installer Section

; $R0 = a DLL: $R0 = its version "a.b.c.d", "" when there is none
Function MsluVersion
  Push $0
  Push $1
  Push $2
  Push $3
  ClearErrors
  GetDllVersion "$R0" $0 $1
  ${If} ${Errors}
    StrCpy $R0 ""
  ${Else}
    IntOp $R0 $0 >> 16
    IntOp $R0 $R0 & 0xFFFF
    IntOp $2 $0 & 0xFFFF
    IntOp $3 $1 >> 16
    IntOp $3 $3 & 0xFFFF
    IntOp $1 $1 & 0xFFFF
    StrCpy $R0 "$R0.$2.$3.$1"
  ${EndIf}
  ClearErrors
  Pop $3
  Pop $2
  Pop $1
  Pop $0
FunctionEnd

; $R0 = a file: $R0 = "ok" Microsoft's unicows.exe, "bad" another file, "?" not checked (no CryptoAPI provider)
Function MsluCheckExe
  Push $0
  Push $1
  Push $2
  Push $3
  Push $4
  Push $5
  Push $6
  Push $7
  Push $8
  Push $9
  StrCpy $9 "bad"
  System::Call "kernel32::CreateFileA(t R0, i 0x80000000, i 1, i 0, i 3, i 0, i 0) i .r0"
  StrCpy $8 $0
  ${If} $0 <> -1
    System::Call "kernel32::GetFileSize(i r0, i 0) i .r1"
    ${If} $1 > 100
    ${AndIf} $1 < 2000000
      System::Alloc $1
      Pop $2
      System::Call "kernel32::ReadFile(i r0, i r2, i r1, *i .r3, i 0) i .r4"
      ${If} $4 <> 0
      ${AndIf} $3 = $1
        StrCpy $9 "?"
        ;PROV_RSA_FULL, CRYPT_VERIFYCONTEXT; CALG_SHA1; HP_HASHVAL
        System::Call "advapi32::CryptAcquireContextA(*i .r5, i 0, i 0, i 1, i 0xF0000000) i .r4"
        ${If} $4 <> 0
          System::Call "advapi32::CryptCreateHash(i r5, i 0x8004, i 0, i 0, *i .r6) i .r4"
          ${If} $4 <> 0
            System::Call "advapi32::CryptHashData(i r6, i r2, i r1, i 0) i .r4"
            ${If} $4 <> 0
              System::Call "advapi32::CryptGetHashParam(i r6, i 2, i r2, *i 20, i 0) i .r4"
              ${If} $4 <> 0
                System::Call "*$2(i .r0, i .r1, i .r3, i .r4, i .r7)"
                IntFmt $0 "%08x" $0
                IntFmt $1 "%08x" $1
                IntFmt $3 "%08x" $3
                IntFmt $4 "%08x" $4
                IntFmt $7 "%08x" $7
                StrCpy $9 "bad"
                ${If} "$0$1$3$4$7" == "${MSLU_SHA1}"
                  StrCpy $9 "ok"
                ${EndIf}
              ${EndIf}
            ${EndIf}
            System::Call "advapi32::CryptDestroyHash(i r6)"
          ${EndIf}
          System::Call "advapi32::CryptReleaseContext(i r5, i 0)"
        ${EndIf}
      ${EndIf}
      System::Free $2
    ${EndIf}
    System::Call "kernel32::CloseHandle(i r8)"
  ${EndIf}
  StrCpy $R0 $9
  Pop $9
  Pop $8
  Pop $7
  Pop $6
  Pop $5
  Pop $4
  Pop $3
  Pop $2
  Pop $1
  Pop $0
FunctionEnd

; $R1 = unicows.exe: unpacks it; $R1 = the DLL or "" when that failed
Function MsluUnpack
  Push $0
  CreateDirectory "$PLUGINSDIR\MSLU"
  Banner::show /NOUNLOAD "$(DESC_INSTALLING) $(DESC_SHORTPRODUCT)..."
  ClearErrors
  ExecWait '"$R1" /t:$PLUGINSDIR\MSLU' $0
  Banner::destroy
  StrCpy $R1 "$PLUGINSDIR\MSLU\unicows.dll"
  Push $R0
  StrCpy $R0 $R1
  Call MsluVersion
  ${If} $R0 != "1.1.3790.0"
    DetailPrint "$(DESC_SHORTPRODUCT): unpacking failed ($0)"
    StrCpy $R1 ""
  ${EndIf}
  Pop $R0
  ClearErrors
  Pop $0
FunctionEnd

; UNICOWS.DLL 1.1.3790.0 into SYSTEM: from the folder of the setup program (unicows.dll or unicows.exe), otherwise from the
; Internet Archive when the user agrees. Nothing is changed on the disk before the file is there.
Section "MSLU" SECPRODUCT

  StrCpy $R0 "$SYSDIR\unicows.dll"
  Call MsluVersion
  StrCmp $R0 "1.1.3790.0" lbl_Skip

  InitPluginsDir
  StrCpy $R0 "$EXEDIR\unicows.dll"
  StrCpy $R1 $R0
  Call MsluVersion
  StrCmp $R0 "1.1.3790.0" lbl_Copy
  ${If} $R0 != ""
    DetailPrint "$R1: version $R0, 1.1.3790.0 is needed"
  ${EndIf}

  StrCpy $R1 "$EXEDIR\unicows.exe"
  ${If} ${FileExists} "$R1"
    StrCpy $R0 $R1
    Call MsluCheckExe
    ${If} $R0 == "bad"
      DetailPrint "$R1: not Microsoft's file, not used"
    ${Else}
      Call MsluUnpack
      StrCmp $R1 "" 0 lbl_Copy
    ${EndIf}
  ${EndIf}

  MessageBox MB_ICONEXCLAMATION|MB_YESNO "$(DESC_PRODUCT_DECISION)" /SD IDNO IDNO lbl_Manual
  DetailPrint "$(DESC_DOWNLOADING1) $(DESC_SHORTPRODUCT)..."
  StrCpy $R1 "$PLUGINSDIR\unicows.exe"
  nsisdl::download /TIMEOUT=30000 "${URL_PRODUCT}" "$R1"
  Pop $0
  ${If} $0 != "success"
    DetailPrint "$(DESC_DOWNLOADFAILED) $0"
    Goto lbl_Manual
  ${EndIf}
  StrCpy $R0 $R1
  Call MsluCheckExe
  ${If} $R0 != "ok"
    DetailPrint "$(DESC_DOWNLOADFAILED) the file could not be verified ($R0)"
    Goto lbl_Manual
  ${EndIf}
  Call MsluUnpack
  StrCmp $R1 "" 0 lbl_Copy

  lbl_Manual:
  DetailPrint "UNICOWS.DLL 1.1.3790.0 is missing: ${URL_MANUAL}"
  MessageBox MB_ICONINFORMATION|MB_OK "$(DESC_PRODUCT_MANUAL)" /SD IDOK
  Abort

  lbl_Copy:
  DetailPrint "$(DESC_INSTALLING) $(DESC_SHORTPRODUCT): $R1"
  CreateDirectory "$INSTDIR"
  CopyFiles /SILENT "$R1" "$INSTDIR\mslu.tmp"
  SetFileAttributes "$INSTDIR\mslu.tmp" NORMAL
  Rename /REBOOTOK "$INSTDIR\mslu.tmp" "$SYSDIR\unicows.dll"

  lbl_Skip:

SectionEnd

Section "Install"

  SetDetailsView show
  
  SetOutPath "$INSTDIR"
  
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\RunServicesOnce" "KexNeedsReboot" ""

  ;Revert KERNEL32.DLL file patch in case of upgrade
  IfFileExists "$WINDIR\SYSBCKUP\KERNEL32.DLL" 0 +7
    GetTempFileName $0 "$SYSDIR"
    Delete $0
    Rename /REBOOTOK "$WINDIR\SYSBCKUP\KERNEL32.DLL" $0
    Rename /REBOOTOK $0 "$SYSDIR\kernel32.dll"
    Delete "$INSTDIR\kernel32.bak"
    Goto Revert_Done

  IfFileExists "$INSTDIR\kernel32.bak" 0 +6
    GetTempFileName $0 "$SYSDIR"
    Delete $0
    Rename /REBOOTOK "$INSTDIR\kernel32.bak" $0
    Rename /REBOOTOK $0 "$SYSDIR\kernel32.dll"
    Goto Revert_Done
  
  Revert_Done:
  
  Delete /REBOOTOK "$INSTDIR\setupkex.exe"

  ;Files to install
  
  ;UpdateDLL_Func params:
  ;$R4 - target; $R5 - tempdir; $R6 - register?; $R7 - source
  GetTempFileName $0 "$INSTDIR"
  File /oname=$0 "Core\${FLAVOUR}\KernelEx.dll"
  StrCpy $R4 "$INSTDIR\KernelEx.dll"
  StrCpy $R6 "0"
  StrCpy $R7 $0
  Call UpgradeDLL_Func
  
  GetTempFileName $0 "$INSTDIR"
  File /oname=$0 "apilibs\kexbases\${FLAVOUR}\kexbases.dll"
  StrCpy $R4 "$INSTDIR\kexbases.dll"
  StrCpy $R6 "0"
  StrCpy $R7 $0
  Call UpgradeDLL_Func
  
  GetTempFileName $0 "$INSTDIR"
  File /oname=$0 "apilibs\kexbasen\${FLAVOUR}\kexbasen.dll"
  StrCpy $R4 "$INSTDIR\kexbasen.dll"
  StrCpy $R6 "0"
  StrCpy $R7 $0
  Call UpgradeDLL_Func
  
  GetTempFileName $0 "$INSTDIR"
  File /oname=$0 "sheet\${FLAVOUR}\sheet.dll"
  StrCpy $R4 "$INSTDIR\sheet.dll"
  StrCpy $R6 "1"
  StrCpy $R7 $0
  Call UpgradeDLL_Func
  
  GetTempFileName $0 "$INSTDIR"
  File /oname=$0 "kexCOM\${FLAVOUR}\kexCOM.dll"
  StrCpy $R4 "$INSTDIR\kexCOM.dll"
  StrCpy $R6 "1"
  StrCpy $R7 $0
  Call UpgradeDLL_Func

  SetOverwrite on
  
  File apilibs\core.ini
  File apilibs\settings.reg
  File license.txt
  File "Release Notes.txt"
  
  GetTempFileName $0 "$INSTDIR"
  File /oname=$0 "vxd\${FLAVOUR}\VKrnlEx.vxd"
  Delete "$INSTDIR\VKrnlEx.vxd"
  Rename /REBOOTOK $0 "$INSTDIR\VKrnlEx.vxd"
  
  GetTempFileName $0 "$INSTDIR"
  File /oname=$0 auxiliary\msimg32.dll
  Delete "$INSTDIR\msimg32.dll"
  Rename /REBOOTOK $0  "$INSTDIR\msimg32.dll"
  WriteRegStr HKLM "Software\KernelEx\KnownDLLs" \
    "MSIMG32" "MSIMG32.DLL"
  
  GetTempFileName $0 "$INSTDIR"
  File /oname=$0 auxiliary\pdh.dll
  Delete "$INSTDIR\pdh.dll"
  Rename /REBOOTOK $0  "$INSTDIR\pdh.dll"
  WriteRegStr HKLM "Software\KernelEx\KnownDLLs" \
    "PDH" "PDH.DLL"
  
  GetTempFileName $0 "$INSTDIR"
  File /oname=$0 auxiliary\psapi.dll
  Delete "$INSTDIR\psapi.dll"
  Rename /REBOOTOK $0  "$INSTDIR\psapi.dll"
  WriteRegStr HKLM "Software\KernelEx\KnownDLLs" \
    "PSAPI" "PSAPI.DLL"
  
  GetTempFileName $0 "$INSTDIR"
  File /oname=$0 auxiliary\uxtheme.dll
  Delete "$INSTDIR\uxtheme.dll"
  Rename /REBOOTOK $0  "$INSTDIR\uxtheme.dll"
  WriteRegStr HKLM "Software\KernelEx\KnownDLLs" \
    "UXTHEME" "UXTHEME.DLL"
  
  GetTempFileName $0 "$INSTDIR"
  File /oname=$0 auxiliary\wtsapi32.dll
  Delete "$INSTDIR\wtsapi32.dll"
  Rename /REBOOTOK $0  "$INSTDIR\wtsapi32.dll"
  WriteRegStr HKLM "Software\KernelEx\KnownDLLs" \
    "WTSAPI32" "WTSAPI32.DLL"
  
  GetTempFileName $0 "$INSTDIR"
  File /oname=$0 auxiliary\userenv.dll
  Delete "$INSTDIR\userenv.dll"
  Rename /REBOOTOK $0  "$INSTDIR\userenv.dll"
  WriteRegStr HKLM "Software\KernelEx\KnownDLLs" \
    "USERENV" "USERENV.DLL"
  
  ${If} ${IsWin95}
    !insertmacro AUX95_INSTALL shfolder.dll SHFOLDER
    !insertmacro AUX95_INSTALL sensapi.dll SENSAPI
    !insertmacro AUX95_INSTALL powrprof.dll POWRPROF
    !insertmacro AUX95_INSTALL hid.dll HID
    !insertmacro AUX95_INSTALL oleacc.dll OLEACC
    !insertmacro AUX95_INSTALL cfgmgr32.dll CFGMGR32
    !insertmacro AUX95_INSTALL setupapi.dll SETUPAPI
    !insertmacro AUX95_INSTALL iphlpapi.dll IPHLPAPI
    !insertmacro AUX95_INSTALL cabinet.dll CABINET
    !insertmacro AUX95_INSTALL usp10.dll USP10
    !insertmacro AUX95_INSTALL sti.dll STI
    !insertmacro AUX95_INSTALL streamci.dll STREAMCI
    !insertmacro AUX95_INSTALL ctl3d32.dll CTL3D32
    !insertmacro AUX95_INSTALL ksuser.dll KSUSER
    !insertmacro AUX95_INSTALL twain_32.dll TWAIN_32
    !insertmacro AUX95_INSTALL mscms.dll MSCMS
    ;SSE95.VXD. Before pre-release 7 it was installed only when chosen, for all programs, and had no AllPrograms value
    GetTempFileName $0 "$INSTDIR"
    File /oname=$0 "sse95\SSE95.vxd"
    Delete "$INSTDIR\SSE95.vxd"
    Rename /REBOOTOK $0 "$INSTDIR\SSE95.vxd"
    ReadRegStr $0 HKLM "System\CurrentControlSet\Services\VxD\SSE95" "StaticVxD"
    ClearErrors
    ReadRegDWORD $1 HKLM "System\CurrentControlSet\Services\VxD\SSE95" "AllPrograms"
    ${If} ${Errors}
      StrCpy $1 0
      ${If} $0 != ""
        StrCpy $1 1
      ${EndIf}
      WriteRegDWORD HKLM "System\CurrentControlSet\Services\VxD\SSE95" "AllPrograms" $1
    ${EndIf}
    ClearErrors
    WriteRegStr HKLM "System\CurrentControlSet\Services\VxD\SSE95" "StaticVxD" "$INSTDIR\SSE95.vxd"
    ;the missing Microsoft updates for Windows 95 (UPDATES95.TXT; the page after the configuration shows them)
    Call K95LogUpdates
  ${EndIf}

  SetOverwrite lastused
  
  ExecWait '"$WINDIR\regedit.exe" /s "$INSTDIR\settings.reg"'
  Delete "$INSTDIR\settings.reg"
  
  CreateDirectory $WINDIR\AppPatch\Custom
  File /oname=$WINDIR\AppPatch\Custom\KernelEx.sdb "util\sdbcreate\sdbdb\KernelEx.sdb"  
  File "util\sdbcreate\sdbdb\kexsdb.i.reg"
  ExecWait '"$WINDIR\regedit.exe" /s "$INSTDIR\kexsdb.i.reg"'
  Delete "$INSTDIR\kexsdb.i.reg"

  ;Store installation folder
  WriteRegStr HKLM "Software\KernelEx" "InstallDir" $INSTDIR
  
  ;Store run key
  WriteRegStr HKLM "System\CurrentControlSet\Services\VxD\VKRNLEX" "StaticVxD" "$INSTDIR\VKrnlEx.vxd"
  WriteRegStr HKLM "System\CurrentControlSet\Control\MPRServices\KernelEx" "DLLName" "$INSTDIR\KernelEx.dll"
  WriteRegStr HKLM "System\CurrentControlSet\Control\MPRServices\KernelEx" "EntryPoint" "_MprStart@4"
  WriteRegDWORD HKLM "System\CurrentControlSet\Control\MPRServices\KernelEx" "StackSize" 0x1000
  
  ;Store uninstaller key
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\KernelEx" "DisplayName" "KernelEx 95 ${VERSION}"
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\KernelEx" "UninstallString" '"$INSTDIR\uninstall.exe"'
  
  ;Write verifier
  SetOverWrite on
  File verify\${FLAVOUR}\verify.exe
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Run" \
    "KexVerify" "$INSTDIR\verify.exe"
  SetOverwrite lastused
  
  ;Create uninstaller
  WriteUninstaller "$INSTDIR\Uninstall.exe"

  ;Create shortcuts
  !insertmacro MUI_STARTMENU_WRITE_BEGIN Application
    CreateDirectory "$SMPROGRAMS\$StartMenuFolder"
    CreateShortCut "$SMPROGRAMS\$StartMenuFolder\Release Notes.lnk" "$INSTDIR\Release Notes.txt"
    CreateShortCut "$SMPROGRAMS\$StartMenuFolder\Verify Installation.lnk" "$INSTDIR\verify.exe"
    ;the names used before the name was KernelEx 95
    Delete "$SMPROGRAMS\$StartMenuFolder\KernelEx Home Page.lnk"
    Delete "$SMPROGRAMS\$StartMenuFolder\KernelEx Wiki.lnk"
    CreateShortCut "$SMPROGRAMS\$StartMenuFolder\KernelEx 95 Home Page.lnk" "https://github.com/VC-Sandbox/KernelEx-95"
    CreateShortCut "$SMPROGRAMS\$StartMenuFolder\Original KernelEx Wiki.lnk" "http://kernelex.sourceforge.net/wiki/"
    CreateShortCut "$SMPROGRAMS\$StartMenuFolder\Uninstall.lnk" "$INSTDIR\Uninstall.exe"
  !insertmacro MUI_STARTMENU_WRITE_END

  SetRebootFlag true

SectionEnd

;--------------------------------
;Uninstaller Section

Section "Uninstall"

  SetDetailsView show

  ;Files to uninstall
  IfFileExists "$WINDIR\SYSBCKUP\KERNEL32.DLL" 0 +5
    GetTempFileName $0 "$SYSDIR"
    Delete $0
    CopyFiles /SILENT "$WINDIR\SYSBCKUP\KERNEL32.DLL" $0
    Rename /REBOOTOK $0 "$SYSDIR\kernel32.dll"

  Delete /REBOOTOK "$INSTDIR\KernelEx.dll"
  Delete /REBOOTOK "$INSTDIR\kexbases.dll"
  Delete /REBOOTOK "$INSTDIR\kexbasen.dll"
  Delete "$INSTDIR\core.ini"
  UnRegDLL "$INSTDIR\sheet.dll"
  Delete /REBOOTOK "$INSTDIR\sheet.dll"
  UnRegDLL "$INSTDIR\kexCOM.dll"
  Delete /REBOOTOK "$INSTDIR\kexCOM.dll"
  Delete "$INSTDIR\license.txt"
  Delete "$INSTDIR\Release Notes.txt"
  
  Delete /REBOOTOK "$INSTDIR\VKrnlEx.vxd"
  
  Delete /REBOOTOK "$INSTDIR\msimg32.dll"
  DeleteRegValue HKLM "Software\KernelEx\KnownDLLs" "MSIMG32"
  Delete /REBOOTOK "$INSTDIR\pdh.dll"
  DeleteRegValue HKLM "Software\KernelEx\KnownDLLs" "PDH"
  Delete /REBOOTOK "$INSTDIR\psapi.dll"
  DeleteRegValue HKLM "Software\KernelEx\KnownDLLs" "PSAPI"
  Delete /REBOOTOK "$INSTDIR\uxtheme.dll"
  DeleteRegValue HKLM "Software\KernelEx\KnownDLLs" "UXTHEME"
  Delete /REBOOTOK "$INSTDIR\wtsapi32.dll"
  DeleteRegValue HKLM "Software\KernelEx\KnownDLLs" "WTSAPI32"
  Delete /REBOOTOK "$INSTDIR\userenv.dll"
  DeleteRegValue HKLM "Software\KernelEx\KnownDLLs" "USERENV"

  ;Windows 95 parts (nothing to do on Windows 98/ME)
  !insertmacro AUX95_UNINSTALL shfolder.dll SHFOLDER
  !insertmacro AUX95_UNINSTALL sensapi.dll SENSAPI
  !insertmacro AUX95_UNINSTALL powrprof.dll POWRPROF
  !insertmacro AUX95_UNINSTALL hid.dll HID
  !insertmacro AUX95_UNINSTALL oleacc.dll OLEACC
  !insertmacro AUX95_UNINSTALL cfgmgr32.dll CFGMGR32
  !insertmacro AUX95_UNINSTALL setupapi.dll SETUPAPI
  !insertmacro AUX95_UNINSTALL iphlpapi.dll IPHLPAPI
  !insertmacro AUX95_UNINSTALL cabinet.dll CABINET
  !insertmacro AUX95_UNINSTALL usp10.dll USP10
  !insertmacro AUX95_UNINSTALL sti.dll STI
  !insertmacro AUX95_UNINSTALL streamci.dll STREAMCI
  !insertmacro AUX95_UNINSTALL ctl3d32.dll CTL3D32
  !insertmacro AUX95_UNINSTALL ksuser.dll KSUSER
  !insertmacro AUX95_UNINSTALL twain_32.dll TWAIN_32
  !insertmacro AUX95_UNINSTALL mscms.dll MSCMS
  Delete /REBOOTOK "$INSTDIR\SSE95.vxd"
  Delete "$INSTDIR\UPDATES95.TXT"
  DeleteRegKey HKLM "System\CurrentControlSet\Services\VxD\SSE95"
  
  File "util\sdbcreate\sdbdb\kexsdb.u.reg"
  ExecWait '"$WINDIR\regedit.exe" /s "$INSTDIR\kexsdb.u.reg"'
  Delete "$INSTDIR\kexsdb.u.reg"
  Delete /REBOOTOK "$WINDIR\AppPatch\Custom\KernelEx.sdb"
  RMDir "$WINDIR\AppPatch\Custom"
  
  Delete "$INSTDIR\verify.exe"
  DeleteRegValue HKLM "Software\Microsoft\Windows\CurrentVersion\Run" "KexVerify"

  Delete "$INSTDIR\Uninstall.exe"

  RMDir /r "$INSTDIR\MSLU"
  WriteINIStr $WINDIR\wininit.ini Rename DIRNUL $INSTDIR

  ;remove Start Menu shortcuts
  !insertmacro MUI_STARTMENU_GETFOLDER Application $StartMenuFolder
  RMDir /r "$SMPROGRAMS\$StartMenuFolder"

  MessageBox MB_ICONQUESTION|MB_YESNO|MB_DEFBUTTON2 "$(DESC_SETTINGS_PRESERVE)" IDYES +2 IDNO 0
    DeleteRegKey HKLM "Software\KernelEx"
  
  DeleteRegKey HKLM "System\CurrentControlSet\Services\VxD\VKRNLEX"
  DeleteRegKey HKLM "System\CurrentControlSet\Control\MPRServices\KernelEx"
  DeleteRegKey /ifempty HKLM "System\CurrentControlSet\Control\MPRServices"
  
  DeleteRegKey HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\KernelEx"
  
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\RunServicesOnce" "KexNeedsReboot" ""
  SetRebootFlag true

SectionEnd

;--------------------------------
; Detect obsolete pre-4.0 KUP or KEX
Function DetectOldKex

  System::Call "kernel32::KUPVersion(m .r0)"
  StrCmp $0 "" 0 +4
    System::Call "kernel32::KEXVersion(m .r0)"
    StrCmp $0 "" 0 +2
      Return
  StrCpy $1 $0 1 0
  IntCmp $1 4 +3 0 +3
    MessageBox MB_ICONSTOP|MB_OK "Setup has detected previous version of KernelEx ($0) installed on this computer. Please uninstall it before continuing."
    Abort

FunctionEnd

;--------------------------------
; We can't predict future... downgrading from higher version is forbidden
Function DetectDowngrade

  System::Call "kernelex::kexGetKEXVersion() i.r0 ? u"
  StrCmp $0 "" 0 +2
    Return
  IntCmp $0 ${_VERSION_CODE} +3 +3 0
    MessageBox MB_ICONSTOP|MB_OK "Can't downgrade. Please uninstall currently installed version of KernelEx before continuing."
    Abort

FunctionEnd

;--------------------------------
;.onInit

Function .onInit

  ${If} ${IsWin98}
  ${OrIf} ${IsWinME}
  Goto lbl_Ok
  ${EndIf}

  ;Windows 95: OSR 2 or later (build 1111, the one KernelEx's Windows 95 support was proven on)
  ${If} ${IsWin95}
    ${WinVerGetBuild} $0
    IntCmp $0 1111 lbl_Ok 0 lbl_Ok
    MessageBox MB_ICONSTOP|MB_OK "On Windows 95 this program requires Windows 95 OSR 2 (Windows 95 B or C)."
    Abort
  ${EndIf}
  
  MessageBox MB_ICONSTOP|MB_OK "This program requires Windows 95 OSR 2, Windows 98 or Windows Millennium."
  Abort
  
  lbl_Ok:

  ReadRegStr $0 HKLM "Software\Microsoft\Windows\CurrentVersion\RunServicesOnce" "KexNeedsReboot"
  IfErrors +3
    MessageBox MB_ICONSTOP|MB_OK "Detected unfinished previous installation.$\n\
      You have to restart the system in order to complete it before you can proceed further."
    Abort

  Call DetectOldKex
  Call DetectDowngrade

FunctionEnd

Function un.onInit

  ;in Safe Mode KernelEx is not active: no restart is needed first. Somebody whose Windows does not get through the first
  ;start after the installation has to get rid of it here
  System::Call "user32::GetSystemMetrics(i 67) i .r0"   ;SM_CLEANBOOT
  StrCmp $0 "0" 0 lbl_SafeMode

  ReadRegStr $0 HKLM "Software\Microsoft\Windows\CurrentVersion\RunServicesOnce" "KexNeedsReboot"
  IfErrors +3
    MessageBox MB_ICONSTOP|MB_OK "Detected unfinished previous installation.$\n\
      You have to restart the system in order to complete it before you can proceed further."
    Abort

  lbl_SafeMode:

FunctionEnd
