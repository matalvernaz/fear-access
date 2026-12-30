# Listens to the game's own audio level through Windows (its audio session's peak meter, the
# one the volume mixer shows), so a test can tell whether a sound played without anyone at the
# speakers. Prints, per game audio session on every active output device, its state and the
# loudest peak in each time slice (0 silent to 100 full scale).
#
#   powershell -ExecutionPolicy Bypass -File tools\drive\audio_meter.ps1 -Seconds 4
#   powershell -ExecutionPolicy Bypass -File tools\drive\audio_meter.ps1 -Seconds 6 -Channels
#
# -Channels prints each channel's peak per slice as well (left/right first), to tell where a
# sound was placed: "12/3" is louder on the left. A peak meter sees the whole mix: music and
# ambience as well, so measure a quiet baseline first.
param([double]$Seconds = 4, [int]$SliceMs = 100, [string]$Process = "FEAR", [switch]$Channels)
$ErrorActionPreference = "Stop"

Add-Type -TypeDefinition @"
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;

namespace FearAudioMeter {
    [ComImport, Guid("BCDE0395-E52F-467C-8E3D-C4579291692E")] class MMDeviceEnumerator {}

    [Guid("A95664D2-9614-4F35-A746-DE8DB63617E6"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    interface IMMDeviceEnumerator {
        [PreserveSig] int EnumAudioEndpoints(int dataFlow, int stateMask, out IMMDeviceCollection devices);
    }
    [Guid("0BD7A1BE-7A1A-44DB-8397-CC5392387B5E"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    interface IMMDeviceCollection {
        [PreserveSig] int GetCount(out int count);
        [PreserveSig] int Item(int index, out IMMDevice device);
    }
    [Guid("D666063F-1587-4E43-81F1-B948E807363F"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    interface IMMDevice {
        [PreserveSig] int Activate(ref Guid iid, int clsCtx, IntPtr activationParams,
                                   [MarshalAs(UnmanagedType.IUnknown)] out object iface);
        [PreserveSig] int OpenPropertyStore(int access, out IntPtr store);
        [PreserveSig] int GetId([MarshalAs(UnmanagedType.LPWStr)] out string id);
    }
    [Guid("77AA99A0-1BD6-484F-8BC7-2C654C9A9B6F"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    interface IAudioSessionManager2 {
        [PreserveSig] int GetAudioSessionControl(IntPtr groupingParam, int flags, out IntPtr control);
        [PreserveSig] int GetSimpleAudioVolume(IntPtr groupingParam, int flags, out IntPtr volume);
        [PreserveSig] int GetSessionEnumerator(out IAudioSessionEnumerator sessions);
    }
    [Guid("E2F5BB11-0570-40CA-ACDD-3AA01277DEE8"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    interface IAudioSessionEnumerator {
        [PreserveSig] int GetCount(out int count);
        [PreserveSig] int GetSession(int index, [MarshalAs(UnmanagedType.IUnknown)] out object session);
    }
    [Guid("bfb7ff88-7239-4fc9-8fa2-07c950be9c6d"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    interface IAudioSessionControl2 {
        [PreserveSig] int GetState(out int state);
        [PreserveSig] int GetDisplayName(out IntPtr name);
        [PreserveSig] int SetDisplayName(IntPtr name, IntPtr context);
        [PreserveSig] int GetIconPath(out IntPtr path);
        [PreserveSig] int SetIconPath(IntPtr path, IntPtr context);
        [PreserveSig] int GetGroupingParam(out Guid param);
        [PreserveSig] int SetGroupingParam(IntPtr param, IntPtr context);
        [PreserveSig] int RegisterAudioSessionNotification(IntPtr client);
        [PreserveSig] int UnregisterAudioSessionNotification(IntPtr client);
        [PreserveSig] int GetSessionIdentifier(out IntPtr id);
        [PreserveSig] int GetSessionInstanceIdentifier(out IntPtr id);
        [PreserveSig] int GetProcessId(out uint pid);
    }
    [Guid("C02216F6-8C67-4B5B-9D00-D008E73E0064"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    interface IAudioMeterInformation {
        [PreserveSig] int GetPeakValue(out float peak);
        [PreserveSig] int GetMeteringChannelCount(out int count);
        [PreserveSig] int GetChannelsPeakValues(int count, [Out, MarshalAs(UnmanagedType.LPArray, SizeParamIndex = 0)] float[] peaks);
    }

    public class Session {
        public string Device;
        public uint Pid;
        public int State;
        internal IAudioMeterInformation Meter;
        public float Peak() { float p; return Meter.GetPeakValue(out p) == 0 ? p : -1f; }
        public int Channels() { int n; return Meter.GetMeteringChannelCount(out n) == 0 ? n : 0; }
        public float[] ChannelPeaks(int n) {
            var peaks = new float[n];
            return n > 0 && Meter.GetChannelsPeakValues(n, peaks) == 0 ? peaks : null;
        }
    }

    public static class Finder {
        public static List<Session> For(HashSet<uint> pids) {
            var found = new List<Session>();
            var enumerator = (IMMDeviceEnumerator)new MMDeviceEnumerator();
            IMMDeviceCollection devices;
            if (enumerator.EnumAudioEndpoints(0, 1, out devices) != 0) return found;   // render, active
            int count; devices.GetCount(out count);
            for (int d = 0; d < count; d++) {
                IMMDevice device; if (devices.Item(d, out device) != 0) continue;
                string id; device.GetId(out id);
                Guid iid = typeof(IAudioSessionManager2).GUID;
                object o; if (device.Activate(ref iid, 23, IntPtr.Zero, out o) != 0) continue;  // CLSCTX_ALL
                var manager = (IAudioSessionManager2)o;
                IAudioSessionEnumerator sessions; if (manager.GetSessionEnumerator(out sessions) != 0) continue;
                int n; sessions.GetCount(out n);
                for (int i = 0; i < n; i++) {
                    object s; if (sessions.GetSession(i, out s) != 0) continue;
                    var control = (IAudioSessionControl2)s;
                    uint pid; control.GetProcessId(out pid);
                    if (!pids.Contains(pid)) continue;
                    int state; control.GetState(out state);
                    found.Add(new Session { Device = id, Pid = pid, State = state, Meter = (IAudioMeterInformation)s });
                }
            }
            return found;
        }
    }
}
"@

$pids = New-Object 'System.Collections.Generic.HashSet[uint32]'
foreach ($p in Get-Process -Name $Process -ErrorAction SilentlyContinue) { [void]$pids.Add([uint32]$p.Id) }
if ($pids.Count -eq 0) { "$Process is not running."; exit 1 }
$sessions = [FearAudioMeter.Finder]::For($pids)
if ($sessions.Count -eq 0) { "No audio session for $Process on any active output device."; exit 0 }
$states = @("inactive", "active", "expired")

$slices = [int][Math]::Ceiling($Seconds * 1000 / $SliceMs)
$peaks = @{}
$chanCount = @{}
$chanPeaks = @{}
foreach ($s in $sessions) {
    $peaks[$s] = New-Object double[] $slices
    $chanCount[$s] = if ($Channels) { $s.Channels() } else { 0 }
    $rows = New-Object 'object[]' $slices
    for ($i = 0; $i -lt $slices; $i++) { $rows[$i] = New-Object double[] ([Math]::Max(1, $chanCount[$s])) }
    $chanPeaks[$s] = $rows
}
$clock = [Diagnostics.Stopwatch]::StartNew()
"metering started at $(Get-Date -Format 'HH:mm:ss.fff')"
while ($clock.ElapsedMilliseconds -lt $Seconds * 1000) {
    $slice = [int][Math]::Floor($clock.ElapsedMilliseconds / $SliceMs)
    if ($slice -ge $slices) { break }
    foreach ($s in $sessions) {
        $p = $s.Peak()
        if ($p -gt $peaks[$s][$slice]) { $peaks[$s][$slice] = $p }
        $n = $chanCount[$s]
        if ($n -gt 0) {
            $cp = $s.ChannelPeaks($n)
            if ($cp) {
                $row = $chanPeaks[$s][$slice]
                for ($c = 0; $c -lt $n; $c++) { if ($cp[$c] -gt $row[$c]) { $row[$c] = $cp[$c] } }
            }
        }
    }
    Start-Sleep -Milliseconds 10
}
foreach ($s in $sessions) {
    $line = ($peaks[$s] | ForEach-Object { [int][Math]::Round($_ * 100) }) -join " "
    "pid $($s.Pid), session $($states[$s.State]) on $($s.Device)"
    "  peaks per $SliceMs ms: $line"
    $n = $chanCount[$s]
    if ($n -gt 0) {
        $cells = foreach ($row in $chanPeaks[$s]) {
            ($row | ForEach-Object { [int][Math]::Round($_ * 100) }) -join "/"
        }
        "  $n channels per $SliceMs ms: $($cells -join ' ')"
    }
}
