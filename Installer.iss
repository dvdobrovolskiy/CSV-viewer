[Setup]
AppName=CSV Viewer
AppVersion=1.0.0
DefaultDirName={pf}\CSV Viewer
DefaultGroupName=CSV Viewer
OutputDir=.
OutputBaseFilename=CSVViewerSetup

[Files]
Source: "build\csv_viewer.exe"; DestDir: "{app}"

[Icons]
Name: "{group}\CSV Viewer"; Filename: "{app}\csv_viewer.exe"
Name: "{commondesktop}\CSV Viewer"; Filename: "{app}\csv_viewer.exe"