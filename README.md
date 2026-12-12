# HomeSeat 2

**Experimental research prototype.** HomeSeat 2 is a Windows user-mode prototype for configuring exactly two workstations and testing device attribution and communication between agents. Two independently usable physical workstations for separate signed-in Windows users remain an open engineering and licensing question. The prototype does not yet provide that functionality.

## Build

Use an x64 Visual Studio developer command prompt with the Windows SDK, CMake and the .NET Framework C# compiler available. Run these commands from the source root. Keep all six executables together in the build directory so the configuration UI can find inventory and the coordinator can launch its agent.

~~~bat
cmake -S . -B build -G "NMake Makefiles" -DCMAKE_BUILD_TYPE=Release
cmake --build build
"%WINDIR%\Microsoft.NET\Framework64\v4.0.30319\csc.exe" /nologo /target:winexe /out:build\homeseat-config.exe /reference:System.Windows.Forms.dll /reference:System.Drawing.dll src\Configuration.cs
~~~

## Run

| Program | Use |
| --- | --- |
| homeseat-inventory | Enumerate input devices. Use --displays for monitors visible to this desktop. |
| homeseat-config | Detect and assign devices, save workstations.config, start or stop a configuration preview. Supports --self-test. |
| homeseat-input-counter | Show keyboard and mouse counters. Use --bindings FILE for a live assigned-device run, --check-bindings FILE for a plan check, --sample FILE for a timed sample, or --self-test. |
| homeseat-sessions | Show read-only diagnostics about existing Windows sessions. |
| homeseat-coordinator | Start and supervise two agents. Ctrl+C ends supervision. Use --self-test for the IPC integration test. |
| homeseat-agent | Normally launched by the coordinator. For an existing second logon use the coordinator's JOIN output. |

### Controlled cross-session mode

Use an authorized test machine with two existing standard user logons. In the coordinator's PowerShell process set HOMESEAT_TEST_MACHINE to the explicitly approved computer name and HOMESEAT_TEST_USER to the second local account's unqualified name. Start build\homeseat-coordinator.exe --cross-session. From the second logon run the printed JOIN command (the text after JOIN) in Command Prompt while keeping the first account signed in. Both users must be able to read and execute the build. This mode checks the computer name, resolves the local account SID and checks the connecting agent's OS-reported session and identity. Empty settings fail closed. These settings apply to the experiment only. Do not commit their values, configuration files, logs or inventories.

See [architecture and test evidence](docs/PROTOTYPE.md) and [release rights and attribution](docs/ATTRIBUTION.md).

## License

HomeSeat 2 is licensed under the [MIT License](LICENSE). Copyright (c) 2026 Md. Sakib Hossain.

See [CONTRIBUTING.md](CONTRIBUTING.md) for reporting results and proposing changes.
