using System;
using System.IO.Ports;
using System.Management;
using System.Net;
using System.Net.Sockets;
using System.Text;
using System.Threading;

namespace ConsoleApp2;

public static class AppConfig
{
    public const int DefaultUdpPort = 1337;
    public const int MakcuBaudRateInitial = 115200;
    public const int MakcuBaudRateAfterInit = 4000000;
    public const string TargetVid = "1A86";
    public const string TargetPid = "55D3";
    public const int SerialWriteTimeout = 1000;
    public const int BootDelayMilliseconds = 2000;
    public const int RetryDelayMilliseconds = 1000;
    public const int MaxInitRetries = 3;
}

internal class Program
{
    private static string? _currentComPort;
    private static bool _isRunning = true;
    private static readonly object _lock = new();
    private static UdpClient? _udpClient;
    private static KmNetCommandProcessor? _processor;
    private static int _udpPort = AppConfig.DefaultUdpPort;
    private static CancellationTokenSource _cts = new();
    private static SerialPort? _serialPort;

    private static void Main(string[] args)
    {
        try
        {
            Console.WriteLine("Starting MAKCU Net Code Forwarder...");

            _currentComPort = FindComPort(AppConfig.TargetVid, AppConfig.TargetPid);
            if (string.IsNullOrEmpty(_currentComPort))
            {
                Console.WriteLine("Makcu not found. Please connect Makcu middle USB port to this PC.");
            }
            else
            {
                Console.WriteLine($"Makcu connected on {_currentComPort}");
                Thread.Sleep(AppConfig.BootDelayMilliseconds);
                if (!InitializeMakcu(_currentComPort))
                {
                    _currentComPort = null;
                }
            }

            var monitorThread = new Thread(() => MonitorConnection(AppConfig.TargetVid, AppConfig.TargetPid))
            {
                IsBackground = true,
                Name = "ConnectionMonitor"
            };
            monitorThread.Start();

            while (_isRunning)
            {
                if (string.IsNullOrEmpty(_currentComPort))
                {
                    Thread.Sleep(1000);
                    continue;
                }

                if (_udpClient == null)
                {
                    StartUdpListener();
                }

                if (_udpClient != null)
                {
                    try
                    {
                        var received = _udpClient.ReceiveAsync(_cts.Token).GetAwaiter().GetResult();
                        _processor?.ProcessCommand(received.Buffer, received.RemoteEndPoint);
                    }
                    catch (OperationCanceledException)
                    {
                        continue;
                    }
                    catch (ObjectDisposedException)
                    {
                        continue;
                    }
                    catch (Exception ex)
                    {
                        Console.WriteLine($"Error in receive loop: {ex.Message}");
                        ShutdownUdpListener();
                    }
                }
            }
        }
        catch (Exception ex)
        {
            Console.WriteLine($"Error in Main: {ex.Message}");
        }
        finally
        {
            _isRunning = false;
            ShutdownUdpListener();
            _serialPort?.Close();
            Console.WriteLine("Application shutdown complete.");
        }
    }

    private static bool InitializeMakcu(string comPort)
    {
        for (var attempt = 1; attempt <= AppConfig.MaxInitRetries; attempt++)
        {
            try
            {
                Console.WriteLine($"Initializing Makcu on {comPort} (Attempt {attempt}/{AppConfig.MaxInitRetries})...");

                _serialPort = new SerialPort(comPort, AppConfig.MakcuBaudRateInitial)
                {
                    Parity = Parity.None,
                    DataBits = 8,
                    StopBits = StopBits.One,
                    ReadTimeout = 1,
                    WriteTimeout = AppConfig.SerialWriteTimeout
                };
                _serialPort.Open();

                Thread.Sleep(200);

                var baudRateData = BitConverter.GetBytes(AppConfig.MakcuBaudRateAfterInit);
                var dummyData = new byte[16]; // Fake KM Net packet for init
                var initCommand = KmNetCommandProcessor.BuildUartPacket(dummyData, 0xA5, baudRateData);
                var response = ForwardCommandViaCom(initCommand);

                if (response.Length != 8)
                {
                    throw new Exception($"Invalid init response length: {response.Length}, expected 8 bytes");
                }

                _serialPort.BaudRate = AppConfig.MakcuBaudRateAfterInit;
                _serialPort.DiscardInBuffer();
                _serialPort.DiscardOutBuffer();
                Console.WriteLine("Makcu initialized successfully at 4 Mbps.");
                return true;
            }
            catch (Exception ex)
            {
                Console.WriteLine($"Failed to initialize Makcu: {ex.Message}");
                _serialPort?.Close();
                _serialPort = null;
                if (attempt < AppConfig.MaxInitRetries)
                {
                    Console.WriteLine("Retrying after delay...");
                    Thread.Sleep(AppConfig.RetryDelayMilliseconds);
                }
            }
        }
        Console.WriteLine("Makcu initialization failed after all retries.");
        return false;
    }

    private static void StartUdpListener()
    {
        lock (_lock)
        {
            if (_udpClient == null)
            {
                Console.WriteLine($"Please connect to your chair using\n IP: 127.0.0.1\n PORT: {_udpPort}\n UUID: anything...");
                _udpClient = new UdpClient(_udpPort);
                _cts = new CancellationTokenSource();
                _processor = new KmNetCommandProcessor(_udpClient);
                _processor.PortChanged += newPort =>
                {
                    _udpPort = newPort;
                    ShutdownUdpListener();
                    if (!string.IsNullOrEmpty(_currentComPort) && !InitializeMakcu(_currentComPort))
                    {
                        Console.WriteLine("Reinitialization after port change failed.");
                        _currentComPort = null;
                        return;
                    }
                    StartUdpListener();
                    Console.WriteLine($"Port change requested to {newPort}. Listener restarted.");
                };
            }
        }
    }

    private static void ShutdownUdpListener()
    {
        lock (_lock)
        {
            if (_udpClient != null)
            {
                _cts.Cancel();
                _udpClient.Close();
                _udpClient = null;
                _processor = null;
                Console.WriteLine("UDP listener stopped.");
            }
        }
    }

    private static void MonitorConnection(string targetVid, string targetPid)
    {
        while (_isRunning)
        {
            try
            {
                var newComPort = FindComPort(targetVid, targetPid);
                lock (_lock)
                {
                    if (newComPort != _currentComPort)
                    {
                        if (string.IsNullOrEmpty(newComPort) && !string.IsNullOrEmpty(_currentComPort))
                        {
                            Console.WriteLine($"Makcu disconnected from {_currentComPort}");
                            _currentComPort = null;
                            ShutdownUdpListener();
                        }
                        else if (!string.IsNullOrEmpty(newComPort))
                        {
                            Console.WriteLine(!string.IsNullOrEmpty(_currentComPort)
                                ? $"Makcu disconnected from {_currentComPort}"
                                : "Makcu connected");
                            ShutdownUdpListener();
                            Thread.Sleep(AppConfig.BootDelayMilliseconds);
                            _currentComPort = newComPort;
                            if (InitializeMakcu(newComPort))
                            {
                                StartUdpListener();
                            }
                            else
                            {
                                _currentComPort = null;
                            }
                        }
                    }
                }
            }
            catch (Exception ex)
            {
                Console.WriteLine($"Error in connection monitoring: {ex.Message}");
            }
            Thread.Sleep(1000);
        }
    }

    private static string? FindComPort(string targetVid, string targetPid)
    {
        try
        {
            using var searcher = new ManagementObjectSearcher("SELECT * FROM Win32_PnPEntity WHERE Name LIKE '%(COM%'");
            foreach (var queryObj in searcher.Get())
            {
                var pnpId = queryObj["PNPDeviceID"]?.ToString();
                if (!string.IsNullOrEmpty(pnpId) &&
                    pnpId.IndexOf("VID_" + targetVid, StringComparison.OrdinalIgnoreCase) >= 0 &&
                    pnpId.IndexOf("PID_" + targetPid, StringComparison.OrdinalIgnoreCase) >= 0)
                {
                    var name = queryObj["Name"]?.ToString();
                    if (!string.IsNullOrEmpty(name))
                    {
                        var start = name.IndexOf("(COM", StringComparison.OrdinalIgnoreCase);
                        if (start >= 0)
                        {
                            var end = name.IndexOf(")", start);
                            if (end > start)
                            {
                                return name.Substring(start + 1, end - start - 1);
                            }
                        }
                    }
                }
            }
        }
        catch (Exception ex)
        {
            Console.WriteLine($"Error during COM port search: {ex.Message}");
        }
        return null;
    }

    public static byte[] ForwardCommandViaCom(byte[] command)
    {
        if (_serialPort == null || !_serialPort.IsOpen)
        {
            throw new InvalidOperationException("COM port is not initialized or open.");
        }

        try
        {
            var packet = new byte[2 + command.Length];
            packet[0] = (byte)(command.Length & 0xFF);
            packet[1] = (byte)((command.Length >> 8) & 0xFF);
            Array.Copy(command, 0, packet, 2, command.Length);

            _serialPort.Write(packet, 0, packet.Length);
            Console.WriteLine($"[COM TX] Sent {packet.Length} bytes.");

            var buffer = new byte[8];
            var bytesRead = 0;
            var startTime = DateTime.UtcNow;

            while ((DateTime.UtcNow - startTime).TotalMilliseconds < 1)
            {
                if (_serialPort.BytesToRead >= 8)
                {
                    bytesRead = _serialPort.Read(buffer, 0, 8);
                    if (bytesRead == 8) break;
                }
                Thread.Sleep(0);
            }

            if (bytesRead != 8)
            {
                Console.WriteLine($"[COM RX] Expected 8 bytes, got {bytesRead}");
                return new byte[8];
            }

            Console.WriteLine($"[COM RX] Read {bytesRead} bytes.");
            return buffer;
        }
        catch (Exception ex)
        {
            Console.WriteLine($"[COM Error] {ex.Message}");
            return new byte[8];
        }
    }
}