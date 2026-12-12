# Architecture and evidence

Raw Input supplies a device handle for each packet. The input counter maps the observed device to a configured seat and updates that seat's consumer. In a recorded test one consumer received 46 key presses and 44 releases, while the other received 1,376 mouse packets. Neither received events from the other device. The run recorded zero read errors and zero unattributed packets.

The coordinator hosts local-only named pipes. Registration checks process or account identity and uses the OS-reported Windows session ID. Existing tests cover wrong identity, malformed registration, disconnection and reconnection. In a previous experiment with two signed-in Windows accounts, agents sent 62 and 61 heartbeats during the same ten-second interval. One logon was disconnected from the physical console. The experiment establishes concurrent agent execution and IPC.

A configuration preview and two consumers leave the physical console under Windows control. A second fully independent workstation would require a supported local interactive terminal, physical monitor and HID assignment through sign-in and lock, and applicable rights for simultaneous users. No kernel driver or provider for those features is included.

Reference interfaces include [Microsoft Child Sessions](https://learn.microsoft.com/en-us/windows/win32/termserv/child-sessions) and the [indirect display driver model](https://learn.microsoft.com/en-us/windows-hardware/drivers/display/indirect-display-driver-model-overview). A loopback child session lacks its own lock and logon screen. An indirect monitor alone supplies no independent physical terminal.
