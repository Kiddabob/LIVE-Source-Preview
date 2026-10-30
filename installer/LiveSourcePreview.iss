#define MyAppName "Live Source Preview"
#define MyAppVersion "1.3.0"
#define MyAppPublisher "Kiddabob"
#ifndef PluginDll
  #define PluginDll "..\\dist\\obs-plugins\\64bit\\live-source-preview.dll"
#endif

[Setup]
AppId={{8D5D816B-D8E9-4E91-BE2F-3B491B24D498}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppPublisher={#MyAppPublisher}
DefaultDirName={autopf}\obs-studio
DisableProgramGroupPage=yes
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir=..\dist
OutputBaseFilename=Live-Source-Preview-v{#MyAppVersion}-Windows-x64-Setup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
UninstallDisplayName={#MyAppName}
UninstallFilesDir={commonappdata}\Live Source Preview\Uninstall
CloseApplications=yes
RestartApplications=no

[Files]
Source: "{#PluginDll}"; DestDir: "{app}\obs-plugins\64bit"; Flags: ignoreversion; Check: IsInstallMode

[Icons]
Name: "{commonprograms}\Live Source Preview\Restore OBS Backup"; Filename: "{commonappdata}\Live Source Preview\Recovery\Live-Source-Preview-Recovery.exe"; Parameters: "/RESTORE"; WorkingDir: "{commonappdata}\Live Source Preview\Recovery"; Check: IsInstallMode
Name: "{commonprograms}\Live Source Preview\Open OBS Backups"; Filename: "{sys}\explorer.exe"; Parameters: """{commonappdata}\Live Source Preview\OBS Backups"""; Check: IsInstallMode

[Code]
var
  ActionPage: TInputOptionWizardPage;
  BackupCreatedThisRun: Boolean;
  RestorePerformedThisRun: Boolean;
  LatestBackupDir: String;
  LatestBackupObsPath: String;

function BackupBaseDir(): String;
begin
  Result := ExpandConstant('{commonappdata}\Live Source Preview\OBS Backups');
end;

function LatestPointerFile(): String;
begin
  Result := AddBackslash(BackupBaseDir()) + 'latest.txt';
end;

function RecoveryExePath(): String;
begin
  Result := ExpandConstant('{commonappdata}\Live Source Preview\Recovery\Live-Source-Preview-Recovery.exe');
end;

function OBSLooksInstalled(Path: String): Boolean;
begin
  Result := FileExists(AddBackslash(Path) + 'bin\64bit\obs64.exe');
end;

function IsInstallMode(): Boolean;
begin
  Result := (ActionPage = nil) or (ActionPage.SelectedValueIndex = 0);
end;

function HasRestoreParameter(): Boolean;
var
  I: Integer;
begin
  Result := False;
  for I := 1 to ParamCount do
  begin
    if CompareText(ParamStr(I), '/RESTORE') = 0 then
    begin
      Result := True;
      Exit;
    end;
  end;
end;

function ReadObsPathFromMetadata(BackupDir: String): String;
var
  Lines: TArrayOfString;
begin
  Result := '';
  if not LoadStringsFromFile(AddBackslash(BackupDir) + 'backup-info.txt', Lines) then
    Exit;

  if GetArrayLength(Lines) = 0 then
    Exit;

  if Pos('OBSPath=', Lines[0]) = 1 then
    Result := Copy(Lines[0], 9, Length(Lines[0]) - 8);
end;

function LoadLatestBackup(): Boolean;
var
  Lines: TArrayOfString;
begin
  Result := False;
  LatestBackupDir := '';
  LatestBackupObsPath := '';

  if not LoadStringsFromFile(LatestPointerFile(), Lines) then
    Exit;
  if GetArrayLength(Lines) = 0 then
    Exit;

  LatestBackupDir := Trim(Lines[0]);
  if (LatestBackupDir = '') or
     (not DirExists(AddBackslash(LatestBackupDir) + 'obs-studio')) then
    Exit;

  LatestBackupObsPath := ReadObsPathFromMetadata(LatestBackupDir);
  if LatestBackupObsPath = '' then
    Exit;

  Result := True;
end;

function IsOBSRunning(): Boolean;
var
  ResultCode: Integer;
  TempFile: String;
  Lines: TArrayOfString;
  Params: String;
  I: Integer;
begin
  Result := False;
  TempFile := ExpandConstant('{tmp}\live-source-preview-tasklist.txt');
  DeleteFile(TempFile);

  Params := '/C tasklist /FI "IMAGENAME eq obs64.exe" /NH > "' + TempFile + '" 2>NUL';
  if Exec(ExpandConstant('{cmd}'), Params, '', SW_HIDE, ewWaitUntilTerminated, ResultCode) then
  begin
    if LoadStringsFromFile(TempFile, Lines) then
    begin
      for I := 0 to GetArrayLength(Lines) - 1 do
      begin
        if Pos('obs64.exe', LowerCase(Lines[I])) > 0 then
        begin
          Result := True;
          Break;
        end;
      end;
    end;
  end;

  DeleteFile(TempFile);
end;

function RunRobocopy(SourceDir, DestDir, LogFile: String; Mirror: Boolean): Boolean;
var
  ResultCode: Integer;
  Params: String;
  ModeArg: String;
begin
  if Mirror then
    ModeArg := '/MIR'
  else
    ModeArg := '/E';

  Params := '/C robocopy "' + SourceDir + '" "' + DestDir + '" ' + ModeArg +
    ' /COPY:DAT /DCOPY:DAT /R:1 /W:1 /XJ /NFL /NDL /NP /LOG:"' + LogFile + '"';

  Result := Exec(ExpandConstant('{cmd}'), Params, '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
  if Result then
    Result := ResultCode < 8;
end;

procedure BackupUserConfigSafetyCopy(BackupDir: String);
var
  UserObsDir: String;
  ConfigDest: String;
  LogFile: String;
  SourceDir: String;
  CopyOK: Boolean;
begin
  { This is only a safety copy. Automatic rollback deliberately never writes it back. }
  UserObsDir := ExpandConstant('{userappdata}\obs-studio');
  ConfigDest := AddBackslash(BackupDir) + 'user-config-safety-copy';
  LogFile := AddBackslash(BackupDir) + 'user-config-backup.log';

  SourceDir := AddBackslash(UserObsDir) + 'basic\scenes';
  if DirExists(SourceDir) then
  begin
    ForceDirectories(AddBackslash(ConfigDest) + 'basic\scenes');
    CopyOK := RunRobocopy(SourceDir, AddBackslash(ConfigDest) + 'basic\scenes', LogFile, False);
  end;

  SourceDir := AddBackslash(UserObsDir) + 'basic\profiles';
  if DirExists(SourceDir) then
  begin
    ForceDirectories(AddBackslash(ConfigDest) + 'basic\profiles');
    CopyOK := RunRobocopy(SourceDir, AddBackslash(ConfigDest) + 'basic\profiles', LogFile, False);
  end;

  if FileExists(AddBackslash(UserObsDir) + 'global.ini') then
  begin
    ForceDirectories(ConfigDest);
    CopyOK := CopyFile(AddBackslash(UserObsDir) + 'global.ini', AddBackslash(ConfigDest) + 'global.ini', False);
  end;
end;

function CreateOBSBackup(ObsPath: String; var CreatedBackupDir: String): Boolean;
var
  Stamp: String;
  BackupDir: String;
  BackupObsDir: String;
  LogFile: String;
  MetadataLines: TArrayOfString;
  PointerLines: TArrayOfString;
begin
  Result := False;
  CreatedBackupDir := '';

  Stamp := GetDateTimeString('yyyy-mm-dd_hh-nn-ss', '-', ':');
  BackupDir := AddBackslash(BackupBaseDir()) + Stamp;
  BackupObsDir := AddBackslash(BackupDir) + 'obs-studio';
  LogFile := AddBackslash(BackupDir) + 'obs-program-backup.log';

  if not ForceDirectories(BackupObsDir) then
    Exit;

  if not RunRobocopy(ObsPath, BackupObsDir, LogFile, True) then
    Exit;

  SetArrayLength(MetadataLines, 4);
  MetadataLines[0] := 'OBSPath=' + ObsPath;
  MetadataLines[1] := 'Created=' + GetDateTimeString('yyyy-mm-dd hh:nn:ss', '-', ':');
  MetadataLines[2] := 'PluginVersion={#MyAppVersion}';
  MetadataLines[3] := 'RestoreScope=OBS program directory only';

  if not SaveStringsToUTF8File(AddBackslash(BackupDir) + 'backup-info.txt', MetadataLines, False) then
    Exit;

  { A scene/profile copy is useful in an emergency, but failure here must not
    invalidate the program backup. Automatic restore never overwrites it. }
  BackupUserConfigSafetyCopy(BackupDir);

  if not ForceDirectories(BackupBaseDir()) then
    Exit;
  SetArrayLength(PointerLines, 1);
  PointerLines[0] := BackupDir;
  if not SaveStringsToUTF8File(LatestPointerFile(), PointerLines, False) then
    Exit;

  CreatedBackupDir := BackupDir;
  Result := True;
end;

function RestoreLatestOBSBackup(): Boolean;
var
  LogFile: String;
begin
  Result := False;
  if not LoadLatestBackup() then
    Exit;

  if not ForceDirectories(LatestBackupObsPath) then
    Exit;

  LogFile := AddBackslash(LatestBackupDir) + 'obs-program-restore.log';
  Result := RunRobocopy(
    AddBackslash(LatestBackupDir) + 'obs-studio',
    LatestBackupObsPath,
    LogFile,
    True);
end;

function StoreRecoveryInstaller(): Boolean;
var
  RecoveryDir: String;
  SourceExe: String;
begin
  Result := False;
  RecoveryDir := ExpandConstant('{commonappdata}\Live Source Preview\Recovery');
  SourceExe := ExpandConstant('{srcexe}');

  if not ForceDirectories(RecoveryDir) then
    Exit;

  if CompareText(SourceExe, RecoveryExePath()) = 0 then
  begin
    Result := True;
    Exit;
  end;

  Result := CopyFile(SourceExe, RecoveryExePath(), False);
end;

procedure InitializeWizard();
begin
  BackupCreatedThisRun := False;
  RestorePerformedThisRun := False;

  ActionPage := CreateInputOptionPage(
    wpWelcome,
    'Choose an action',
    'Install Live Source Preview or recover OBS.',
    'The installer creates a full OBS program-folder backup before installing the plugin.',
    True,
    False);

  ActionPage.Add('Install or update Live Source Preview (create a backup first)');
  ActionPage.Add('Restore the most recent OBS backup');

  if HasRestoreParameter() then
    ActionPage.SelectedValueIndex := 1
  else
    ActionPage.SelectedValueIndex := 0;
end;

function ShouldSkipPage(PageID: Integer): Boolean;
begin
  Result := False;
  if not IsInstallMode() then
  begin
    if (PageID = wpSelectDir) or
       (PageID = wpSelectProgramGroup) or
       (PageID = wpSelectTasks) then
      Result := True;
  end;
end;

function NextButtonClick(CurPageID: Integer): Boolean;
begin
  Result := True;

  if CurPageID = ActionPage.ID then
  begin
    if not IsInstallMode() then
    begin
      if not LoadLatestBackup() then
      begin
        MsgBox(
          'No usable OBS backup was found.' + #13#10#13#10 +
          'Expected backup pointer:' + #13#10 + LatestPointerFile(),
          mbError, MB_OK);
        Result := False;
        Exit;
      end;

      WizardForm.DirEdit.Text := LatestBackupObsPath;
    end;
  end;

  if (CurPageID = wpSelectDir) and IsInstallMode() then
  begin
    if not OBSLooksInstalled(WizardDirValue) then
    begin
      Result := MsgBox(
        'OBS Studio was not detected in:' + #13#10 + WizardDirValue + #13#10#13#10 +
        'If OBS is installed in a custom folder, choose that OBS Studio folder.' + #13#10#13#10 +
        'Continue anyway?',
        mbConfirmation, MB_YESNO) = IDYES;
    end;
  end;
end;

function UpdateReadyMemo(
  Space, NewLine, MemoUserInfoInfo, MemoDirInfo, MemoTypeInfo,
  MemoComponentsInfo, MemoGroupInfo, MemoTasksInfo: String): String;
begin
  if IsInstallMode() then
  begin
    Result :=
      'Action:' + NewLine +
      Space + 'Install/update Live Source Preview v{#MyAppVersion}' + NewLine + NewLine +
      'OBS installation:' + NewLine +
      Space + WizardDirValue + NewLine + NewLine +
      'Safety:' + NewLine +
      Space + 'A timestamped copy of the complete OBS program directory will be created first.' + NewLine +
      Space + 'A separate safety copy of OBS scene collections/profiles is also retained.' + NewLine +
      Space + 'The automatic rollback does NOT overwrite your current scenes or profiles.';
  end
  else
  begin
    LoadLatestBackup();
    Result :=
      'Action:' + NewLine +
      Space + 'Restore the most recent OBS program backup' + NewLine + NewLine +
      'Backup:' + NewLine +
      Space + LatestBackupDir + NewLine + NewLine +
      'Restore destination:' + NewLine +
      Space + LatestBackupObsPath + NewLine + NewLine +
      'Your current OBS scenes and profiles will NOT be overwritten.' + NewLine + NewLine +
      'Important:' + NewLine +
      Space + 'This is a full program-folder rollback. OBS plugins or program files added after this backup will be removed.';
  end;
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  CreatedBackupDir: String;
begin
  Result := '';
  NeedsRestart := False;

  if IsOBSRunning() then
  begin
    Result :=
      'OBS Studio is still running. Close OBS completely, then continue.' + #13#10#13#10 +
      'This is required so the backup/restore is consistent and no plugin DLL is locked.';
    Exit;
  end;

  if IsInstallMode() then
  begin
    if not OBSLooksInstalled(WizardDirValue) then
    begin
      Result := 'OBS Studio could not be verified at: ' + WizardDirValue;
      Exit;
    end;

    if not BackupCreatedThisRun then
    begin
      WizardForm.PreparingLabel.Caption := 'Creating OBS safety backup...';
      if not CreateOBSBackup(WizardDirValue, CreatedBackupDir) then
      begin
        Result :=
          'The OBS backup could not be completed, so the plugin has NOT been installed.' + #13#10#13#10 +
          'Check free disk space and permissions, then try again.';
        Exit;
      end;

      BackupCreatedThisRun := True;
    end;
  end
  else
  begin
    if not RestorePerformedThisRun then
    begin
      WizardForm.PreparingLabel.Caption := 'Restoring OBS from the most recent backup...';
      if not RestoreLatestOBSBackup() then
      begin
        Result :=
          'The OBS restore did not complete successfully.' + #13#10#13#10 +
          'Your backup has been left untouched. See the restore log in:' + #13#10 +
          LatestBackupDir;
        Exit;
      end;

      RestorePerformedThisRun := True;
    end;
  end;
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if (CurStep = ssInstall) and IsInstallMode() and BackupCreatedThisRun then
  begin
    if not StoreRecoveryInstaller() then
      RaiseException('The recovery copy of the installer could not be stored. The plugin installation has been stopped before its DLL was copied.');
  end;
end;

procedure CurPageChanged(CurPageID: Integer);
begin
  if CurPageID = wpFinished then
  begin
    if RestorePerformedThisRun then
    begin
      WizardForm.FinishedHeadingLabel.Caption := 'OBS backup restored';
      WizardForm.FinishedLabel.Caption :=
        'The OBS program directory has been restored to the state captured before the plugin installation/update.' + #13#10#13#10 +
        'Your current scenes and profiles were left unchanged.';
    end
    else if BackupCreatedThisRun then
    begin
      WizardForm.FinishedLabel.Caption :=
        'Live Source Preview has been installed.' + #13#10#13#10 +
        'A rollback copy of OBS was created first. If OBS fails to start, use Start > Live Source Preview > Restore OBS Backup.';
    end;
  end;
end;
