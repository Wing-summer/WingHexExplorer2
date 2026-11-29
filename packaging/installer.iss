[Setup]
@SETUP_DIRECTIVES@
DisableProgramGroupPage=yes
Compression=lzma2
SolidCompression=yes

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"
Name: "chinesesimplified"; MessagesFile: "@PAYLOAD@\installer\ChineseSimplified.isl"

[CustomMessages]
english.ViewReadme=View the README
chinesesimplified.ViewReadme=查看 README
english.ReadmeFile=README_en.md
chinesesimplified.ReadmeFile=README.md

[Files]
Source: "@PAYLOAD@\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs; Excludes: "installer\*,*.pdb,*.lnk"

[Icons]
Name: "{group}\WingHexExplorer2"; Filename: "{app}\@EXECUTABLE@"; WorkingDir: "{app}"
Name: "{group}\WingHexDiff"; Filename: "{app}\@EXECUTABLE@"; Parameters: "--diff"; IconFilename: "{app}\icons\app-diff.ico"; WorkingDir: "{app}"
Name: "{group}\WingHexScript"; Filename: "{app}\@EXECUTABLE@"; Parameters: "--script"; IconFilename: "{app}\icons\app-script.ico"; WorkingDir: "{app}"

[Run]
Filename: "{sys}\notepad.exe"; Parameters: """{app}\{cm:ReadmeFile}"""; Description: "{cm:ViewReadme}"; Flags: postinstall skipifsilent unchecked runasoriginaluser

@INSTALLATION_SECTIONS@
