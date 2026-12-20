; Instalador de Hex para Windows (Inno Setup 6). No se compila a mano:
; build-installer.ps1 prepara la carpeta con windeployqt y llama a ISCC con
; /DAppVersion=<versión del CMakeLists> y /DSourceDir=<esa carpeta>.
;
; Se instala por usuario, sin pedir permisos de administrador, en
; %LOCALAPPDATA%\Programs\Hex: así Hex puede actualizarse solo más adelante
; ejecutando el instalador nuevo en silencio. Quien quiera puede elegir
; instalarlo para todos los usuarios en el primer paso. Las conversaciones y
; los ajustes viven en %APPDATA%\Hex-core y no se tocan al instalar,
; actualizar ni desinstalar.

#ifndef AppVersion
  #error Falta /DAppVersion=x.y.z
#endif
#ifndef SourceDir
  #error Falta /DSourceDir=<carpeta con hex-core.exe y sus DLL>
#endif
#ifndef OutputDir
  #define OutputDir "."
#endif

[Setup]
; No cambiar nunca: es lo que reconoce una instalación anterior al actualizar.
AppId={{55973782-6164-4FCD-B850-3CCC4AB2AFBB}
AppName=Hex
AppVersion={#AppVersion}
AppVerName=Hex {#AppVersion}
AppPublisher=Hex
AppPublisherURL=https://github.com/andres-agv/Hex-core
AppSupportURL=https://github.com/andres-agv/Hex-core/issues
AppUpdatesURL=https://github.com/andres-agv/Hex-core/releases
DefaultDirName={autopf}\Hex
DefaultGroupName=Hex
DisableProgramGroupPage=yes
DisableDirPage=auto
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
OutputDir={#OutputDir}
OutputBaseFilename=Hex-setup-x64
SetupIconFile=..\..\app\assets\hex.ico
UninstallDisplayIcon={app}\hex-core.exe
UninstallDisplayName=Hex
WizardStyle=modern
Compression=lzma2/max
SolidCompression=yes
; Si Hex está abierto, se cierra antes de copiar y se vuelve a abrir al final.
CloseApplications=yes
RestartApplications=no
ShowLanguageDialog=auto

[Languages]
Name: "es"; MessagesFile: "compiler:Languages\Spanish.isl"
Name: "en"; MessagesFile: "compiler:Default.isl"

[CustomMessages]
es.LaunchHex=Abrir Hex
en.LaunchHex=Open Hex

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"

[InstallDelete]
; Lo de una versión anterior que ya no venga: Qt cambia de DLL y de plugins.
Type: filesandordirs; Name: "{app}\qml"
Type: filesandordirs; Name: "{app}\*.dll"

[Files]
Source: "{#SourceDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Registry]
; «Abrir Hex al iniciar el equipo» lo apunta Hex (`SystemStart`), no el
; instalador; al desinstalar se quita.
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: none; ValueName: "Hex"; Flags: uninsdeletevalue dontcreatekey

[Icons]
Name: "{autoprograms}\Hex"; Filename: "{app}\hex-core.exe"
Name: "{autodesktop}\Hex"; Filename: "{app}\hex-core.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\hex-core.exe"; Description: "{cm:LaunchHex}"; Flags: nowait postinstall skipifsilent
; Al actualizar desde Hex (en silencio), Hex vuelve a abrirse solo.
Filename: "{app}\hex-core.exe"; Flags: nowait runasoriginaluser; Check: WizardSilent
