using System;
using System.ComponentModel.Design;
using System.Net;
using System.Net.Sockets;
using System.Text;

namespace ConsoleApp2;

internal class KmNetCommandProcessor
{
    private readonly UdpClient _udpClient;
    private int _currentUdpPort;
    private byte _seq = 0;

    // local handled commands
    private const uint CMD_REBOOT = 0xaa8855aa;
    private const uint CMD_CONNECT = 0xaf3c2828;
    private const uint CMD_SETCONFIG = 0x1d3d3323;
    private const uint CMD_SETVIDPID = 0xffed3232;

    IMenuCommandService


    private const uint CMD_MOUSE_MOVE = 0xaede7345;
    private const uint CMD_MOUSE_LEFT = 0x9823AE8D;
    private const uint CMD_MOUSE_MIDDLE = 0x97a3AE8D;
    private const uint CMD_MOUSE_RIGHT = 0x238d8212;
    private const uint CMD_MOUSE_WHEEL = 0xffeead38;
    private const uint CMD_MOUSE_AUTOMOVE = 0xaede7346;
    private const uint CMD_KEYBOARD_ALL = 0x123c2c2f;

    private const uint CMD_BAZER_MOVE = 0xa238455a;
    private const uint CMD_MONITOR = 0x27388020;
    private const uint CMD_DEBUG = 0x27382021;
    private const uint CMD_MASK_MOUSE = 0x23234343;
    private const uint CMD_UNMASK_ALL = 0x23344343;



    private const byte UART_CMD_SET_BAUD_RATE = 0xA5;

    public event Action<int>? PortChanged;

    public KmNetCommandProcessor(UdpClient udpClient)
    {
        _udpClient = udpClient ?? throw new ArgumentNullException(nameof(udpClient));
        var localEndPoint = _udpClient.Client.LocalEndPoint as IPEndPoint;
        _currentUdpPort = localEndPoint?.Port ?? AppConfig.DefaultUdpPort;
        _udpClient.Client.ReceiveTimeout = 5000;
    }

    public void ProcessCommand(byte[] data, IPEndPoint remote)
    {
        if (data.Length < 16)
        {
            Console.WriteLine($"[CMD RX] Packet too small ({data.Length} bytes) from {remote}");
            SendErrorResponse("Error: Packet too small", remote);
            return;
        }

        var mac = BitConverter.ToUInt32(data, 0);
        var rand = BitConverter.ToUInt32(data, 4);
        var indexPts = BitConverter.ToUInt32(data, 8);
        var cmd = BitConverter.ToUInt32(data, 12);

        Console.WriteLine($"[CMD RX] mac={mac:X8}, rand={rand:X8}, indexPts={indexPts}, cmd={cmd:X8} from {remote}, length={data.Length}");

        byte[] responsePacket;
        int? newPortToChange = null;

        switch (cmd)
        {
            case CMD_CONNECT:
                responsePacket = new byte[16];
                Array.Copy(data, responsePacket, 16);
                Console.WriteLine("[CMD] Simulating CMD_CONNECT success");
                SendResponse(responsePacket, remote, 0);
                break;

            case CMD_SETCONFIG:
                if (data.Length < 18)
                {
                    Console.WriteLine($"[CMD] CMD_SETCONFIG packet too short ({data.Length} bytes)");
                    responsePacket = new byte[16];
                    Array.Copy(data, responsePacket, 16);
                    SendResponse(responsePacket, remote, -1);
                }
                else
                {
                    var newPort = (data[16] << 8) | data[17];
                    if (newPort < 0 || newPort > 65535)
                    {
                        Console.WriteLine($"[CMD] CMD_SETCONFIG invalid port: {newPort}");
                        responsePacket = new byte[16];
                        Array.Copy(data, responsePacket, 16);
                        SendResponse(responsePacket, remote, -1);
                    }
                    else
                    {
                        _currentUdpPort = newPort;
                        Console.WriteLine($"[CMD] CMD_SETCONFIG updated port to {newPort}");
                        responsePacket = new byte[16];
                        Array.Copy(data, responsePacket, 16);
                        newPortToChange = newPort;
                        SendResponse(responsePacket, remote, 0);
                    }
                }
                break;

            case CMD_REBOOT:
                _currentUdpPort = AppConfig.DefaultUdpPort;
                Console.WriteLine($"[CMD] Simulating CMD_REBOOT success, resetting to port {AppConfig.DefaultUdpPort}");
                responsePacket = new byte[16];
                Array.Copy(data, responsePacket, 16);
                newPortToChange = AppConfig.DefaultUdpPort;
                SendResponse(responsePacket, remote, 0);
                break;

            case CMD_SETVIDPID:
                var vid = (ushort)(rand & 0xffff);
                var pid = (ushort)(rand >> 16);
                responsePacket = new byte[16];
                Array.Copy(data, responsePacket, 16);
                Console.WriteLine($"[CMD] Simulating CMD_SETVIDPID success, VID={vid:X4}, PID={pid:X4}");
                SendResponse(responsePacket, remote, 0);
                break;

            default:
                // Strip mac and rand, forward [indexPts:4][cmd:4][data]
                var uartPacket = data[8..];
                Console.WriteLine($"[CMD] Forwarding cmd=0x{cmd:X8} via COM");
                responsePacket = Program.ForwardCommandViaCom(uartPacket);
                SendResponse(responsePacket, remote, 0);
                break;
        }

        if (newPortToChange.HasValue)
        {
            PortChanged?.Invoke(newPortToChange.Value);
        }

        _seq++;
    }

    public static byte[] BuildUartPacket(byte[] originalData, byte uartCmd, byte[]? additionalData = null)
    {
        var payloadLength = (originalData.Length - 16) + (additionalData?.Length ?? 0);
        if (payloadLength < 0) payloadLength = 0;
        var size = (ushort)(1 + payloadLength);
        var uartPacket = new byte[5 + payloadLength];

        uartPacket[0] = 0xDE;
        uartPacket[1] = 0xAD;
        uartPacket[2] = (byte)(size & 0xFF);
        uartPacket[3] = (byte)(size >> 8);
        uartPacket[4] = uartCmd;

        var offset = 5;
        if (originalData.Length > 16)
        {
            Array.Copy(originalData, 16, uartPacket, offset, originalData.Length - 16);
            offset += originalData.Length - 16;
        }
        if (additionalData != null)
        {
            Array.Copy(additionalData, 0, uartPacket, offset, additionalData.Length);
        }

        return uartPacket;
    }

    private void SendResponse(byte[] responsePacket, IPEndPoint remote, int responseCode)
    {
        try
        {
            _udpClient.Send(responsePacket, responsePacket.Length, remote);
            Console.WriteLine($"[CMD Response] Sent {responsePacket.Length} bytes (code={responseCode}) to {remote}");
        }
        catch (Exception ex)
        {
            Console.WriteLine($"Error sending UDP response: {ex.Message}");
        }
    }

    private void SendErrorResponse(string errorMsg, IPEndPoint remote)
    {
        var response = Encoding.ASCII.GetBytes(errorMsg);
        SendResponse(response, remote, -1);
    }

    public int CurrentUdpPort
    {
        get => _currentUdpPort;
        set => _currentUdpPort = value;
    }
}