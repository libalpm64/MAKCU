/****************************************************************************
 * KMBox Net CLI - All In One
 * --------------------------------------------------------------------------
 * This single file includes:
 *  - All command definitions (#define cmd_...)
 *  - All data structures (cmd_head_t, soft_mouse_t, etc.)
 *  - All kmNet_* function implementations:
 *      * StrToHex
 *      * NetRxReturnHandle
 *      * kmNet_init
 *      * kmNet_mouse_move / left / middle / right / wheel
 *      * kmNet_mouse_all / move_auto / move_beizer
 *      * kmNet_keydown / keyup
 *      * kmNet_monitor + monitor queries
 *      * kmNet_mask_* / unmask
 *      * kmNet_setconfig / setvidpid / debug
 *      * kmNet_reboot
 *  - A CLI main() that calls them.
 *
 * Compile this as one .cpp. No extra headers or libs (besides ws2_32.lib).
 ****************************************************************************/

#include <iostream>
#include <string>
#include <vector>
#include <sstream>
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <time.h>
#include <cctype>       // toupper, isalpha, etc.

#pragma comment(lib, "ws2_32.lib")  // Link Winsock library
#pragma warning(disable : 4996)     // to allow e.g. inet_addr/ctime usage

 // --------------------------------------------------------------------------
 //  Command IDs
 // --------------------------------------------------------------------------
#define cmd_connect         0xaf3c2828
#define cmd_mouse_move      0xaede7345
#define cmd_mouse_left      0x9823AE8D
#define cmd_mouse_middle    0x97a3AE8D
#define cmd_mouse_right     0x238d8212
#define cmd_mouse_wheel     0xffeead38
#define cmd_mouse_automove  0xaede7346
#define cmd_keyboard_all    0x123c2c2f
#define cmd_reboot          0xaa8855aa
#define cmd_bazerMove       0xa238455a
#define cmd_monitor         0x27388020
#define cmd_debug           0x27382021
#define cmd_mask_mouse      0x23234343
#define cmd_unmask_all      0x23344343
#define cmd_setconfig       0x1d3d3323
#define cmd_setvidpid       0xffed3232
#define cmd_showpic         0x12334883

// --------------------------------------------------------------------------
//  Error codes
// --------------------------------------------------------------------------
enum {
    err_creat_socket = -9000,
    err_net_version,
    err_net_rx_timeout,
    err_net_cmd,
    err_net_pts,
    success = 0
};

// Example bitmasks for keyboard modifiers (if you use them)
#ifndef BIT0
#define BIT0 0x01
#define BIT1 0x02
#define BIT2 0x04
#define BIT3 0x08
#define BIT4 0x10
#define BIT5 0x20
#define BIT6 0x40
#define BIT7 0x80
#endif

// --------------------------------------------------------------------------
//  Structures
// --------------------------------------------------------------------------
#pragma pack(1)
typedef struct {
    unsigned int mac;
    unsigned int rand;
    unsigned int indexpts;
    unsigned int cmd;
} cmd_head_t;

typedef struct {
    int button;
    int x;
    int y;
    int wheel;
    int point[10];  // used e.g. for beizer control points
} soft_mouse_t;

typedef struct {
    char ctrl;
    char resvel;
    char button[10];
} soft_keyboard_t;

typedef struct {
    cmd_head_t head;
    union {
        unsigned char      u8buff[1024];
        soft_mouse_t       cmd_mouse;
        soft_keyboard_t    cmd_keyboard;
    };
} client_tx;

typedef struct {
    unsigned char report_id;
    unsigned char buttons;
    short x;
    short y;
    short wheel;
} standard_mouse_report_t;

typedef struct {
    unsigned char report_id;
    unsigned char buttons;
    unsigned char data[10];
} standard_keyboard_report_t;

#pragma pack()

// --------------------------------------------------------------------------
//  Global variables
// --------------------------------------------------------------------------
SOCKET sockClientfd = 0;            // main socket
SOCKADDR_IN addrSrv;
client_tx tx;                       // TX struct
client_tx rx;                       // RX struct
soft_mouse_t softmouse;
soft_keyboard_t softkeyboard;
standard_mouse_report_t hw_mouse;
standard_keyboard_report_t hw_keyboard;
static int monitor_run = 0;
static HANDLE handle_listen = NULL;
static int mask_keyboard_mouse_flag = 0; // used by mask/unmask

// --------------------------------------------------------------------------
//  1) Utility function: StrToHex
// --------------------------------------------------------------------------
unsigned int StrToHex(char* pbSrc, int nLen)
{
    char h1, h2;
    unsigned char s1, s2;
    unsigned int pbDest[16] = { 0 };
    for (int i = 0; i < nLen; i++) {
        h1 = pbSrc[2 * i];
        h2 = pbSrc[2 * i + 1];
        s1 = (unsigned char)(toupper(h1) - 0x30);
        if (s1 > 9) s1 = (unsigned char)(s1 - 7);
        s2 = (unsigned char)(toupper(h2) - 0x30);
        if (s2 > 9) s2 = (unsigned char)(s2 - 7);
        pbDest[i] = s1 * 16 + s2;
    }
    return pbDest[0] << 24 | pbDest[1] << 16 | pbDest[2] << 8 | pbDest[3];
}

// --------------------------------------------------------------------------
//  2) Utility function: NetRxReturnHandle
// --------------------------------------------------------------------------
int NetRxReturnHandle(client_tx* r, client_tx* t)
{
    if (r->head.cmd != t->head.cmd) {
        return err_net_cmd; // mismatch
    }
    if (r->head.indexpts != t->head.indexpts) {
        return err_net_pts; // mismatch
    }
    return 0; // success
}

// --------------------------------------------------------------------------
//  3) kmNet_init
// --------------------------------------------------------------------------
int kmNet_init(char* ip, char* port, char* mac)
{
    WSADATA wsaData;
    int err = WSAStartup(MAKEWORD(1, 1), &wsaData);
    if (err != 0) {
        return err_creat_socket;
    }
    if (LOBYTE(wsaData.wVersion) != 1 || HIBYTE(wsaData.wVersion) != 1) {
        WSACleanup();
        sockClientfd = -1;
        return err_net_version;
    }
    srand((unsigned)time(NULL));  // need <time.h>

    sockClientfd = socket(AF_INET, SOCK_DGRAM, 0);

    DWORD timeout = 5000; // 5 seconds
    setsockopt(sockClientfd, SOL_SOCKET, SO_RCVTIMEO,
        (const char*)&timeout, sizeof(timeout));

    // fill addrSrv
    addrSrv.sin_family = AF_INET;
    addrSrv.sin_port = htons(atoi(port));
    addrSrv.sin_addr.s_addr = inet_addr(ip);

    // fill TX
    tx.head.mac = StrToHex(mac, 4);
    tx.head.rand = rand();
    tx.head.indexpts = 0;
    tx.head.cmd = cmd_connect;

    memset(&softmouse, 0, sizeof(softmouse));
    memset(&softkeyboard, 0, sizeof(softkeyboard));

    // send
    sendto(sockClientfd, (const char*)&tx, sizeof(cmd_head_t), 0,
        (struct sockaddr*)&addrSrv, sizeof(addrSrv));
    Sleep(20);

    // receive
    SOCKADDR_IN sclient;
    int clen = sizeof(sclient);
    err = recvfrom(sockClientfd, (char*)&rx, 1024, 0,
        (struct sockaddr*)&sclient, &clen);
    if (err < 0) {
        return err_net_rx_timeout;
    }
    return NetRxReturnHandle(&rx, &tx);
}

// --------------------------------------------------------------------------
//  4) Mouse Functions
// --------------------------------------------------------------------------
int kmNet_mouse_move(short x, short y)
{
    if (sockClientfd <= 0) return err_creat_socket;

    tx.head.indexpts++;
    tx.head.cmd = cmd_mouse_move;
    tx.head.rand = rand();

    softmouse.x = x;
    softmouse.y = y;
    memcpy(&tx.cmd_mouse, &softmouse, sizeof(soft_mouse_t));

    int length = (int)(sizeof(cmd_head_t) + sizeof(soft_mouse_t));
    sendto(sockClientfd, (const char*)&tx, length, 0,
        (struct sockaddr*)&addrSrv, sizeof(addrSrv));

    // reset
    softmouse.x = 0;
    softmouse.y = 0;

    SOCKADDR_IN sclient;
    int clen = sizeof(sclient);
    int err = recvfrom(sockClientfd, (char*)&rx, 1024, 0,
        (struct sockaddr*)&sclient, &clen);
    if (err < 0) return err_net_rx_timeout;

    return NetRxReturnHandle(&rx, &tx);
}

int kmNet_mouse_left(int isdown)
{
    if (sockClientfd <= 0) return err_creat_socket;

    tx.head.indexpts++;
    tx.head.cmd = cmd_mouse_left;
    tx.head.rand = rand();

    if (isdown) softmouse.button |= 0x01;
    else        softmouse.button &= ~0x01;

    memcpy(&tx.cmd_mouse, &softmouse, sizeof(soft_mouse_t));

    int length = (int)(sizeof(cmd_head_t) + sizeof(soft_mouse_t));
    sendto(sockClientfd, (const char*)&tx, length, 0,
        (struct sockaddr*)&addrSrv, sizeof(addrSrv));

    SOCKADDR_IN sclient;
    int clen = sizeof(sclient);
    int err = recvfrom(sockClientfd, (char*)&rx, 1024, 0,
        (struct sockaddr*)&sclient, &clen);
    if (err < 0) return err_net_rx_timeout;

    return NetRxReturnHandle(&rx, &tx);
}

int kmNet_mouse_middle(int isdown)
{
    if (sockClientfd <= 0) return err_creat_socket;

    tx.head.indexpts++;
    tx.head.cmd = cmd_mouse_middle;
    tx.head.rand = rand();

    if (isdown) softmouse.button |= 0x04;
    else        softmouse.button &= ~0x04;

    memcpy(&tx.cmd_mouse, &softmouse, sizeof(soft_mouse_t));

    int length = (int)(sizeof(cmd_head_t) + sizeof(soft_mouse_t));
    sendto(sockClientfd, (const char*)&tx, length, 0,
        (struct sockaddr*)&addrSrv, sizeof(addrSrv));

    SOCKADDR_IN sclient;
    int clen = sizeof(sclient);
    int err = recvfrom(sockClientfd, (char*)&rx, 1024, 0,
        (struct sockaddr*)&sclient, &clen);
    if (err < 0) return err_net_rx_timeout;

    return NetRxReturnHandle(&rx, &tx);
}

int kmNet_mouse_right(int isdown)
{
    if (sockClientfd <= 0) return err_creat_socket;

    tx.head.indexpts++;
    tx.head.cmd = cmd_mouse_right;
    tx.head.rand = rand();

    if (isdown) softmouse.button |= 0x02;
    else        softmouse.button &= ~0x02;

    memcpy(&tx.cmd_mouse, &softmouse, sizeof(soft_mouse_t));

    int length = (int)(sizeof(cmd_head_t) + sizeof(soft_mouse_t));
    sendto(sockClientfd, (const char*)&tx, length, 0,
        (struct sockaddr*)&addrSrv, sizeof(addrSrv));

    SOCKADDR_IN sclient;
    int clen = sizeof(sclient);
    int err = recvfrom(sockClientfd, (char*)&rx, 1024, 0,
        (struct sockaddr*)&sclient, &clen);
    if (err < 0) return err_net_rx_timeout;

    return NetRxReturnHandle(&rx, &tx);
}

int kmNet_mouse_wheel(int wheel)
{
    if (sockClientfd <= 0) return err_creat_socket;

    tx.head.indexpts++;
    tx.head.cmd = cmd_mouse_wheel;
    tx.head.rand = rand();

    softmouse.wheel = wheel;
    memcpy(&tx.cmd_mouse, &softmouse, sizeof(soft_mouse_t));

    int length = (int)(sizeof(cmd_head_t) + sizeof(soft_mouse_t));

    // reset
    softmouse.wheel = 0;

    sendto(sockClientfd, (const char*)&tx, length, 0,
        (struct sockaddr*)&addrSrv, sizeof(addrSrv));

    SOCKADDR_IN sclient;
    int clen = sizeof(sclient);
    int err = recvfrom(sockClientfd, (char*)&rx, 1024, 0,
        (struct sockaddr*)&sclient, &clen);
    if (err < 0) return err_net_rx_timeout;

    return NetRxReturnHandle(&rx, &tx);
}

// --------------------------------------------------------------------------
//  5) Additional Mouse & Reboot
// --------------------------------------------------------------------------

// Move all at once
int kmNet_mouse_all(int button, int x, int y, int wheel)
{
    if (sockClientfd <= 0) return err_creat_socket;

    tx.head.indexpts++;
    // We'll reuse cmd_mouse_wheel or define a new if you prefer
    tx.head.cmd = cmd_mouse_wheel;
    tx.head.rand = rand();

    softmouse.button = button;
    softmouse.x = x;
    softmouse.y = y;
    softmouse.wheel = wheel;

    memcpy(&tx.cmd_mouse, &softmouse, sizeof(soft_mouse_t));
    int length = (int)(sizeof(cmd_head_t) + sizeof(soft_mouse_t));

    // reset partial
    softmouse.x = 0;
    softmouse.y = 0;
    softmouse.wheel = 0;

    sendto(sockClientfd, (const char*)&tx, length, 0,
        (struct sockaddr*)&addrSrv, sizeof(addrSrv));

    SOCKADDR_IN sclient;
    int clen = sizeof(sclient);
    int err = recvfrom(sockClientfd, (char*)&rx, 1024, 0,
        (struct sockaddr*)&sclient, &clen);
    if (err < 0) return err_net_rx_timeout;

    return NetRxReturnHandle(&rx, &tx);
}

// Move auto
int kmNet_mouse_move_auto(int x, int y, int time_ms)
{
    if (sockClientfd <= 0) return err_creat_socket;

    tx.head.indexpts++;
    tx.head.cmd = cmd_mouse_automove;
    tx.head.rand = time_ms;

    softmouse.x = x;
    softmouse.y = y;

    memcpy(&tx.cmd_mouse, &softmouse, sizeof(soft_mouse_t));
    int length = (int)(sizeof(cmd_head_t) + sizeof(soft_mouse_t));

    softmouse.x = 0;
    softmouse.y = 0;

    sendto(sockClientfd, (const char*)&tx, length, 0,
        (struct sockaddr*)&addrSrv, sizeof(addrSrv));

    SOCKADDR_IN sclient;
    int clen = sizeof(sclient);
    int err = recvfrom(sockClientfd, (char*)&rx, 1024, 0,
        (struct sockaddr*)&sclient, &clen);
    if (err < 0) return err_net_rx_timeout;

    return NetRxReturnHandle(&rx, &tx);
}

// Move beizer
int kmNet_mouse_move_beizer(int x, int y, int ms, int x1, int y1, int x2, int y2)
{
    if (sockClientfd <= 0) return err_creat_socket;

    tx.head.indexpts++;
    tx.head.cmd = cmd_bazerMove;
    tx.head.rand = ms;

    softmouse.x = x;
    softmouse.y = y;
    softmouse.point[0] = x1;
    softmouse.point[1] = y1;
    softmouse.point[2] = x2;
    softmouse.point[3] = y2;

    memcpy(&tx.cmd_mouse, &softmouse, sizeof(soft_mouse_t));
    int length = (int)(sizeof(cmd_head_t) + sizeof(soft_mouse_t));

    softmouse.x = 0;
    softmouse.y = 0;

    sendto(sockClientfd, (const char*)&tx, length, 0,
        (struct sockaddr*)&addrSrv, sizeof(addrSrv));

    SOCKADDR_IN sclient;
    int clen = sizeof(sclient);
    int err = recvfrom(sockClientfd, (char*)&rx, 1024, 0,
        (struct sockaddr*)&sclient, &clen);
    if (err < 0) return err_net_rx_timeout;

    return NetRxReturnHandle(&rx, &tx);
}

// Reboot
int kmNet_reboot(void)
{
    if (sockClientfd <= 0) return err_creat_socket;

    tx.head.indexpts++;
    tx.head.cmd = cmd_reboot;
    tx.head.rand = rand();

    int length = (int)sizeof(cmd_head_t);
    sendto(sockClientfd, (const char*)&tx, length, 0,
        (struct sockaddr*)&addrSrv, sizeof(addrSrv));

    SOCKADDR_IN sclient;
    int clen = sizeof(sclient);
    int err = recvfrom(sockClientfd, (char*)&rx, 1024, 0,
        (struct sockaddr*)&sclient, &clen);

    WSACleanup();
    sockClientfd = -1; // closed after reboot

    if (err < 0) return err_net_rx_timeout;
    return NetRxReturnHandle(&rx, &tx);
}

// --------------------------------------------------------------------------
//  6) Keyboard
// --------------------------------------------------------------------------
int kmNet_keydown(int vkey)
{
    // If it's a special range for modifiers, e.g. 0x80..0x87
    if (vkey >= 0x80 && vkey <= 0x87) {
        // example approach
        switch (vkey) {
        case 0x80: softkeyboard.ctrl |= BIT0; break; // left ctrl
        case 0x81: softkeyboard.ctrl |= BIT1; break; // left shift
        case 0x82: softkeyboard.ctrl |= BIT2; break; // left alt
        case 0x83: softkeyboard.ctrl |= BIT3; break; // left gui
        case 0x84: softkeyboard.ctrl |= BIT4; break; // right ctrl
        case 0x85: softkeyboard.ctrl |= BIT5; break; // right shift
        case 0x86: softkeyboard.ctrl |= BIT6; break; // right alt
        case 0x87: softkeyboard.ctrl |= BIT7; break; // right gui
        }
    }
    else {
        // normal key
        // check if already in the array
        for (int i = 0; i < 10; i++) {
            if (softkeyboard.button[i] == vkey) {
                goto KDOWN_SEND;
            }
        }
        // find empty slot
        for (int i = 0; i < 10; i++) {
            if (softkeyboard.button[i] == 0) {
                softkeyboard.button[i] = (char)vkey;
                goto KDOWN_SEND;
            }
        }
        // if none empty, shift
        for (int i = 0; i < 9; i++) {
            softkeyboard.button[i] = softkeyboard.button[i + 1];
        }
        softkeyboard.button[9] = (char)vkey;
    }

KDOWN_SEND:
    if (sockClientfd <= 0) return err_creat_socket;

    tx.head.indexpts++;
    tx.head.cmd = cmd_keyboard_all;
    tx.head.rand = rand();

    memcpy(&tx.cmd_keyboard, &softkeyboard, sizeof(soft_keyboard_t));
    int length = (int)(sizeof(cmd_head_t) + sizeof(soft_keyboard_t));

    sendto(sockClientfd, (const char*)&tx, length, 0,
        (struct sockaddr*)&addrSrv, sizeof(addrSrv));

    SOCKADDR_IN sclient;
    int clen = sizeof(sclient);
    int err = recvfrom(sockClientfd, (char*)&rx, 1024, 0,
        (struct sockaddr*)&sclient, &clen);
    if (err < 0) return err_net_rx_timeout;
    return NetRxReturnHandle(&rx, &tx);
}

int kmNet_keyup(int vkey)
{
    if (vkey >= 0x80 && vkey <= 0x87) {
        // if it's a modifier
        switch (vkey) {
        case 0x80: softkeyboard.ctrl &= ~BIT0; break;
        case 0x81: softkeyboard.ctrl &= ~BIT1; break;
        case 0x82: softkeyboard.ctrl &= ~BIT2; break;
        case 0x83: softkeyboard.ctrl &= ~BIT3; break;
        case 0x84: softkeyboard.ctrl &= ~BIT4; break;
        case 0x85: softkeyboard.ctrl &= ~BIT5; break;
        case 0x86: softkeyboard.ctrl &= ~BIT6; break;
        case 0x87: softkeyboard.ctrl &= ~BIT7; break;
        }
    }
    else {
        // normal key
        for (int i = 0; i < 10; i++) {
            if (softkeyboard.button[i] == (char)vkey) {
                // remove it
                for (int j = i; j < 9; j++) {
                    softkeyboard.button[j] = softkeyboard.button[j + 1];
                }
                softkeyboard.button[9] = 0;
                break;
            }
        }
    }
    if (sockClientfd <= 0) return err_creat_socket;

    tx.head.indexpts++;
    tx.head.cmd = cmd_keyboard_all;
    tx.head.rand = rand();

    memcpy(&tx.cmd_keyboard, &softkeyboard, sizeof(soft_keyboard_t));
    int length = (int)(sizeof(cmd_head_t) + sizeof(soft_keyboard_t));

    sendto(sockClientfd, (const char*)&tx, length, 0,
        (struct sockaddr*)&addrSrv, sizeof(addrSrv));

    SOCKADDR_IN sclient;
    int clen = sizeof(sclient);
    int err = recvfrom(sockClientfd, (char*)&rx, 1024, 0,
        (struct sockaddr*)&sclient, &clen);
    if (err < 0) return err_net_rx_timeout;
    return NetRxReturnHandle(&rx, &tx);
}

// --------------------------------------------------------------------------
// 7) Monitor (with a thread for listening)
// --------------------------------------------------------------------------
DWORD WINAPI ThreadListenProcess(LPVOID)
{
    WSADATA wsaData;
    WSAStartup(MAKEWORD(2, 2), &wsaData);

    SOCKET sock = socket(AF_INET, SOCK_DGRAM, 0);
    sockaddr_in servAddr;
    memset(&servAddr, 0, sizeof(servAddr));
    servAddr.sin_family = AF_INET;
    servAddr.sin_addr.s_addr = htonl(INADDR_ANY);
    servAddr.sin_port = htons(ntohs(addrSrv.sin_port) + 1);
    bind(sock, (SOCKADDR*)&servAddr, sizeof(SOCKADDR));

    SOCKADDR cliAddr;
    int nSize = sizeof(SOCKADDR);
    char buff[1024];

    // mark monitor_run=2 => monitor_ok
    monitor_run = 2;

    while (monitor_run == 2) {
        int strLen = recvfrom(sock, buff, 1024, 0, &cliAddr, &nSize);
        if (strLen <= 0) break;
        // parse into hw_mouse / hw_keyboard
        if (strLen >= (int)(sizeof(hw_mouse) + sizeof(hw_keyboard))) {
            memcpy(&hw_mouse, buff, sizeof(hw_mouse));
            memcpy(&hw_keyboard, &buff[sizeof(hw_mouse)], sizeof(hw_keyboard));
        }
    }
    closesocket(sock);
    return 0;
}

int kmNet_monitor(int enable)
{
    if (sockClientfd <= 0) return err_creat_socket;

    tx.head.indexpts++;
    tx.head.cmd = cmd_monitor;

    if (enable) {
        // Put port+1 in high word
        tx.head.rand = ((0xaa55 << 16) | (ntohs(addrSrv.sin_port) + 1));
    }
    else {
        tx.head.rand = 0;
    }
    int length = (int)sizeof(cmd_head_t);

    sendto(sockClientfd, (const char*)&tx, length, 0,
        (struct sockaddr*)&addrSrv, sizeof(addrSrv));

    SOCKADDR_IN sclient;
    int clen = sizeof(sclient);
    int err = recvfrom(sockClientfd, (char*)&rx, 1024, 0,
        (struct sockaddr*)&sclient, &clen);
    if (err < 0) return err_net_rx_timeout;

    if (enable) {
        if (handle_listen == NULL) {
            DWORD threadID = 0;
            monitor_run = 1; // monitor_begin
            handle_listen = CreateThread(NULL, 0, ThreadListenProcess, NULL, 0, &threadID);
            // Wait until it becomes monitor_ok=2
            while (monitor_run != 2) {
                Sleep(10);
            }
        }
    }
    else {
        monitor_run = 0;
        handle_listen = NULL;
    }

    return NetRxReturnHandle(&rx, &tx);
}

// queries
int kmNet_monitor_mouse_left() { if (monitor_run != 2) return -1; return (hw_mouse.buttons & 0x01) ? 1 : 0; }
int kmNet_monitor_mouse_middle() { if (monitor_run != 2) return -1; return (hw_mouse.buttons & 0x04) ? 1 : 0; }
int kmNet_monitor_mouse_right() { if (monitor_run != 2) return -1; return (hw_mouse.buttons & 0x02) ? 1 : 0; }
int kmNet_monitor_mouse_side1() { if (monitor_run != 2) return -1; return (hw_mouse.buttons & 0x08) ? 1 : 0; }
int kmNet_monitor_mouse_side2() { if (monitor_run != 2) return -1; return (hw_mouse.buttons & 0x10) ? 1 : 0; }

int kmNet_monitor_keyboard(short vk)
{
    if (monitor_run != 2) return -1;
    unsigned char k = (unsigned char)(vk & 0xff);

    // check modifiers
    if (k >= 0x80 && k <= 0x87) {
        switch (k) {
        case 0x80: return (hw_keyboard.buttons & BIT0) ? 1 : 0;
        case 0x81: return (hw_keyboard.buttons & BIT1) ? 1 : 0;
        case 0x82: return (hw_keyboard.buttons & BIT2) ? 1 : 0;
        case 0x83: return (hw_keyboard.buttons & BIT3) ? 1 : 0;
        case 0x84: return (hw_keyboard.buttons & BIT4) ? 1 : 0;
        case 0x85: return (hw_keyboard.buttons & BIT5) ? 1 : 0;
        case 0x86: return (hw_keyboard.buttons & BIT6) ? 1 : 0;
        case 0x87: return (hw_keyboard.buttons & BIT7) ? 1 : 0;
        }
    }
    // normal keys
    for (int i = 0; i < 10; i++) {
        if (hw_keyboard.data[i] == k) return 1;
    }
    return 0;
}

// --------------------------------------------------------------------------
// 8) Mask/Unmask
// --------------------------------------------------------------------------
int kmNet_debug(short port, char enable)
{
    if (sockClientfd <= 0) return err_creat_socket;

    tx.head.indexpts++;
    tx.head.cmd = cmd_debug;
    // put 'port' in low 16, 'enable' in high
    tx.head.rand = (port & 0xffff) | ((enable & 0xff) << 16);

    int length = (int)sizeof(cmd_head_t);
    sendto(sockClientfd, (const char*)&tx, length, 0,
        (struct sockaddr*)&addrSrv, sizeof(addrSrv));

    SOCKADDR_IN sclient;
    int clen = sizeof(sclient);
    int err = recvfrom(sockClientfd, (char*)&rx, 1024, 0,
        (struct sockaddr*)&sclient, &clen);
    if (err < 0) return err_net_rx_timeout;
    return NetRxReturnHandle(&rx, &tx);
}

int kmNet_mask_mouse_left(int enable)
{
    if (sockClientfd <= 0) return err_creat_socket;
    tx.head.indexpts++;
    tx.head.cmd = cmd_mask_mouse;

    if (enable) mask_keyboard_mouse_flag |= BIT0;
    else        mask_keyboard_mouse_flag &= ~BIT0;

    tx.head.rand = mask_keyboard_mouse_flag;
    int length = (int)sizeof(cmd_head_t);

    sendto(sockClientfd, (const char*)&tx, length, 0,
        (struct sockaddr*)&addrSrv, sizeof(addrSrv));
    SOCKADDR_IN sclient;
    int clen = sizeof(sclient);
    int err = recvfrom(sockClientfd, (char*)&rx, 1024, 0,
        (struct sockaddr*)&sclient, &clen);
    if (err < 0) return err_net_rx_timeout;
    return NetRxReturnHandle(&rx, &tx);
}
int kmNet_mask_mouse_right(int enable)
{
    if (sockClientfd <= 0) return err_creat_socket;
    tx.head.indexpts++;
    tx.head.cmd = cmd_mask_mouse;

    if (enable) mask_keyboard_mouse_flag |= BIT1;
    else        mask_keyboard_mouse_flag &= ~BIT1;

    tx.head.rand = mask_keyboard_mouse_flag;
    int length = (int)sizeof(cmd_head_t);

    sendto(sockClientfd, (const char*)&tx, length, 0,
        (struct sockaddr*)&addrSrv, sizeof(addrSrv));
    SOCKADDR_IN sclient;
    int clen = sizeof(sclient);
    int err = recvfrom(sockClientfd, (char*)&rx, 1024, 0,
        (struct sockaddr*)&sclient, &clen);
    if (err < 0) return err_net_rx_timeout;
    return NetRxReturnHandle(&rx, &tx);
}
int kmNet_mask_mouse_middle(int enable)
{
    if (sockClientfd <= 0) return err_creat_socket;
    tx.head.indexpts++;
    tx.head.cmd = cmd_mask_mouse;

    if (enable) mask_keyboard_mouse_flag |= BIT2;
    else        mask_keyboard_mouse_flag &= ~BIT2;

    tx.head.rand = mask_keyboard_mouse_flag;
    int length = (int)sizeof(cmd_head_t);

    sendto(sockClientfd, (const char*)&tx, length, 0,
        (struct sockaddr*)&addrSrv, sizeof(addrSrv));
    SOCKADDR_IN sclient;
    int clen = sizeof(sclient);
    int err = recvfrom(sockClientfd, (char*)&rx, 1024, 0,
        (struct sockaddr*)&sclient, &clen);
    if (err < 0) return err_net_rx_timeout;
    return NetRxReturnHandle(&rx, &tx);
}
int kmNet_mask_mouse_side1(int enable)
{
    if (sockClientfd <= 0) return err_creat_socket;
    tx.head.indexpts++;
    tx.head.cmd = cmd_mask_mouse;

    if (enable) mask_keyboard_mouse_flag |= BIT3;
    else        mask_keyboard_mouse_flag &= ~BIT3;

    tx.head.rand = mask_keyboard_mouse_flag;
    int length = (int)sizeof(cmd_head_t);

    sendto(sockClientfd, (const char*)&tx, length, 0,
        (struct sockaddr*)&addrSrv, sizeof(addrSrv));
    SOCKADDR_IN sclient;
    int clen = sizeof(sclient);
    int err = recvfrom(sockClientfd, (char*)&rx, 1024, 0,
        (struct sockaddr*)&sclient, &clen);
    if (err < 0) return err_net_rx_timeout;
    return NetRxReturnHandle(&rx, &tx);
}
int kmNet_mask_mouse_side2(int enable)
{
    if (sockClientfd <= 0) return err_creat_socket;
    tx.head.indexpts++;
    tx.head.cmd = cmd_mask_mouse;

    if (enable) mask_keyboard_mouse_flag |= BIT4;
    else        mask_keyboard_mouse_flag &= ~BIT4;

    tx.head.rand = mask_keyboard_mouse_flag;
    int length = (int)sizeof(cmd_head_t);

    sendto(sockClientfd, (const char*)&tx, length, 0,
        (struct sockaddr*)&addrSrv, sizeof(addrSrv));
    SOCKADDR_IN sclient;
    int clen = sizeof(sclient);
    int err = recvfrom(sockClientfd, (char*)&rx, 1024, 0,
        (struct sockaddr*)&sclient, &clen);
    if (err < 0) return err_net_rx_timeout;
    return NetRxReturnHandle(&rx, &tx);
}
int kmNet_mask_mouse_x(int enable)
{
    if (sockClientfd <= 0) return err_creat_socket;
    tx.head.indexpts++;
    tx.head.cmd = cmd_mask_mouse;

    if (enable) mask_keyboard_mouse_flag |= BIT5;
    else        mask_keyboard_mouse_flag &= ~BIT5;

    tx.head.rand = mask_keyboard_mouse_flag;
    int length = (int)sizeof(cmd_head_t);

    sendto(sockClientfd, (const char*)&tx, length, 0,
        (struct sockaddr*)&addrSrv, sizeof(addrSrv));
    SOCKADDR_IN sclient;
    int clen = sizeof(sclient);
    int err = recvfrom(sockClientfd, (char*)&rx, 1024, 0,
        (struct sockaddr*)&sclient, &clen);
    if (err < 0) return err_net_rx_timeout;
    return NetRxReturnHandle(&rx, &tx);
}
int kmNet_mask_mouse_y(int enable)
{
    if (sockClientfd <= 0) return err_creat_socket;
    tx.head.indexpts++;
    tx.head.cmd = cmd_mask_mouse;

    if (enable) mask_keyboard_mouse_flag |= BIT6;
    else        mask_keyboard_mouse_flag &= ~BIT6;

    tx.head.rand = mask_keyboard_mouse_flag;
    int length = (int)sizeof(cmd_head_t);

    sendto(sockClientfd, (const char*)&tx, length, 0,
        (struct sockaddr*)&addrSrv, sizeof(addrSrv));
    SOCKADDR_IN sclient;
    int clen = sizeof(sclient);
    int err = recvfrom(sockClientfd, (char*)&rx, 1024, 0,
        (struct sockaddr*)&sclient, &clen);
    if (err < 0) return err_net_rx_timeout;
    return NetRxReturnHandle(&rx, &tx);
}
int kmNet_mask_mouse_wheel(int enable)
{
    if (sockClientfd <= 0) return err_creat_socket;
    tx.head.indexpts++;
    tx.head.cmd = cmd_mask_mouse;

    if (enable) mask_keyboard_mouse_flag |= BIT7;
    else        mask_keyboard_mouse_flag &= ~BIT7;

    tx.head.rand = mask_keyboard_mouse_flag;
    int length = (int)sizeof(cmd_head_t);

    sendto(sockClientfd, (const char*)&tx, length, 0,
        (struct sockaddr*)&addrSrv, sizeof(addrSrv));
    SOCKADDR_IN sclient;
    int clen = sizeof(sclient);
    int err = recvfrom(sockClientfd, (char*)&rx, 1024, 0,
        (struct sockaddr*)&sclient, &clen);
    if (err < 0) return err_net_rx_timeout;
    return NetRxReturnHandle(&rx, &tx);
}

int kmNet_mask_keyboard(short vkey)
{
    if (sockClientfd <= 0) return err_creat_socket;
    tx.head.indexpts++;
    tx.head.cmd = cmd_mask_mouse;

    unsigned char vv = (unsigned char)(vkey & 0xff);
    // store vkey in high byte, mask in low
    tx.head.rand = ((vv << 8) | (mask_keyboard_mouse_flag & 0xff));

    int length = (int)sizeof(cmd_head_t);
    sendto(sockClientfd, (const char*)&tx, length, 0,
        (struct sockaddr*)&addrSrv, sizeof(addrSrv));
    SOCKADDR_IN sclient;
    int clen = sizeof(sclient);
    int err = recvfrom(sockClientfd, (char*)&rx, 1024, 0,
        (struct sockaddr*)&sclient, &clen);
    if (err < 0) return err_net_rx_timeout;
    return NetRxReturnHandle(&rx, &tx);
}
int kmNet_unmask_keyboard(short vkey)
{
    if (sockClientfd <= 0) return err_creat_socket;
    tx.head.indexpts++;
    tx.head.cmd = cmd_unmask_all;

    unsigned char vv = (unsigned char)(vkey & 0xff);
    tx.head.rand = ((vv << 8) | (mask_keyboard_mouse_flag & 0xff));

    int length = (int)sizeof(cmd_head_t);
    sendto(sockClientfd, (const char*)&tx, length, 0,
        (struct sockaddr*)&addrSrv, sizeof(addrSrv));
    SOCKADDR_IN sclient;
    int clen = sizeof(sclient);
    int err = recvfrom(sockClientfd, (char*)&rx, 1024, 0,
        (struct sockaddr*)&sclient, &clen);
    if (err < 0) return err_net_rx_timeout;
    return NetRxReturnHandle(&rx, &tx);
}
int kmNet_unmask_all()
{
    if (sockClientfd <= 0) return err_creat_socket;
    tx.head.indexpts++;
    tx.head.cmd = cmd_unmask_all;

    mask_keyboard_mouse_flag = 0;
    tx.head.rand = 0;

    int length = (int)sizeof(cmd_head_t);
    sendto(sockClientfd, (const char*)&tx, length, 0,
        (struct sockaddr*)&addrSrv, sizeof(addrSrv));

    SOCKADDR_IN sclient;
    int clen = sizeof(sclient);
    int err = recvfrom(sockClientfd, (char*)&rx, 1024, 0,
        (struct sockaddr*)&sclient, &clen);
    if (err < 0) return err_net_rx_timeout;
    return NetRxReturnHandle(&rx, &tx);
}

// --------------------------------------------------------------------------
// 9) setconfig / setvidpid
// --------------------------------------------------------------------------
int kmNet_setconfig(char* ip, unsigned short port)
{
    if (sockClientfd <= 0) return err_creat_socket;

    tx.head.indexpts++;
    tx.head.cmd = cmd_setconfig;
    tx.head.rand = inet_addr(ip);

    tx.u8buff[0] = (unsigned char)(port >> 8);
    tx.u8buff[1] = (unsigned char)(port & 0xff);

    int length = (int)(sizeof(cmd_head_t) + 2);
    sendto(sockClientfd, (const char*)&tx, length, 0,
        (struct sockaddr*)&addrSrv, sizeof(addrSrv));

    SOCKADDR_IN sclient;
    int clen = sizeof(sclient);
    int err = recvfrom(sockClientfd, (char*)&rx, 1024, 0,
        (struct sockaddr*)&sclient, &clen);
    if (err < 0) return err_net_rx_timeout;
    return NetRxReturnHandle(&rx, &tx);
}

int kmNet_setvidpid(unsigned short vid, unsigned short pid)
{
    if (sockClientfd <= 0) return err_creat_socket;

    tx.head.indexpts++;
    tx.head.cmd = cmd_setvidpid;
    // store in rand
    tx.head.rand = (vid & 0xffff) | ((pid & 0xffff) << 16);

    int length = (int)sizeof(cmd_head_t);
    sendto(sockClientfd, (const char*)&tx, length, 0,
        (struct sockaddr*)&addrSrv, sizeof(addrSrv));

    SOCKADDR_IN sclient;
    int clen = sizeof(sclient);
    int err = recvfrom(sockClientfd, (char*)&rx, 1024, 0,
        (struct sockaddr*)&sclient, &clen);
    if (err < 0) return err_net_rx_timeout;

    return NetRxReturnHandle(&rx, &tx);
}

// --------------------------------------------------------------------------
//  Print Help
// --------------------------------------------------------------------------
static void printHelp()
{
    std::cout << "KMBox Net Command Line Interface\n";
    std::cout << "Commands:\n";
    std::cout << "  init <ip> <port> <mac>   - Initialize\n";
    std::cout << "  move <x> <y>             - Move mouse\n";
    std::cout << "  left <0/1>               - Left mouse button\n";
    std::cout << "  right <0/1>              - Right mouse button\n";
    std::cout << "  middle <0/1>             - Middle mouse button\n";
    std::cout << "  wheel <value>            - Mouse wheel\n";
    std::cout << "  reboot                   - Reboot\n";
    std::cout << "  mouseall <btn> <x> <y> <wh>\n";
    std::cout << "  auto <x> <y> <ms>\n";
    std::cout << "  bezier <x> <y> <ms> <x1> <y1> <x2> <y2>\n";
    std::cout << "  keydown <vkey>\n";
    std::cout << "  keyup   <vkey>\n";
    std::cout << "  monitor <0/1>\n";
    std::cout << "  monleft / monmiddle / monright / monside1 / monside2\n";
    std::cout << "  monkey <vkey>\n";
    std::cout << "  mask_left <0/1>   mask_right <0/1>   mask_middle <0/1>\n";
    std::cout << "  mask_side1 <0/1>  mask_side2 <0/1>   mask_x <0/1>\n";
    std::cout << "  mask_y <0/1>      mask_wheel <0/1>\n";
    std::cout << "  mask_keyboard <vkey>  unmask_keyboard <vkey>\n";
    std::cout << "  unmask_all\n";
    std::cout << "  setconfig <ip> <port>\n";
    std::cout << "  setvidpid <vid> <pid>\n";
    std::cout << "  debug <port> <0/1>\n";
    std::cout << "  help\n";
    std::cout << "  exit\n";
}

// --------------------------------------------------------------------------
//  Split a string by whitespace
// --------------------------------------------------------------------------
static std::vector<std::string> split(const std::string& s)
{
    std::vector<std::string> tokens;
    std::stringstream ss(s);
    std::string tok;
    while (ss >> tok) {
        tokens.push_back(tok);
    }
    return tokens;
}

// --------------------------------------------------------------------------
//  main() - The CLI
// --------------------------------------------------------------------------
int main()
{
    std::cout << "KMBox Net CLI - type 'help' for commands\n";
    bool initialized = false;

    for (;;) {
        std::cout << "> ";
        std::string line;
        if (!std::getline(std::cin, line)) {
            break; // EOF or error
        }
        std::vector<std::string> args = split(line);
        if (args.empty()) continue;

        try {
            if (args[0] == "help") {
                printHelp();
            }
            else if (args[0] == "exit") {
                if (initialized) {
                    WSACleanup();
                }
                std::cout << "Exiting...\n";
                return 0;
            }
            else if (args[0] == "init" && args.size() == 4) {
                int r = kmNet_init((char*)args[1].c_str(),
                    (char*)args[2].c_str(),
                    (char*)args[3].c_str());
                std::cout << "Result: " << r
                    << (r == 0 ? " (Success)" : " (Error)") << "\n";
                initialized = (r == 0);
            }
            else if (!initialized && args[0] != "help") {
                std::cout << "Error: Must 'init' first\n";
            }
            else if (args[0] == "move" && args.size() == 3) {
                int x = std::stoi(args[1]);
                int y = std::stoi(args[2]);
                int r = kmNet_mouse_move((short)x, (short)y);
                std::cout << "Result: " << r << "\n";
            }
            else if (args[0] == "left" && args.size() == 2) {
                int down = std::stoi(args[1]);
                int r = kmNet_mouse_left(down);
                std::cout << "Result: " << r << "\n";
            }
            else if (args[0] == "right" && args.size() == 2) {
                int down = std::stoi(args[1]);
                int r = kmNet_mouse_right(down);
                std::cout << "Result: " << r << "\n";
            }
            else if (args[0] == "middle" && args.size() == 2) {
                int down = std::stoi(args[1]);
                int r = kmNet_mouse_middle(down);
                std::cout << "Result: " << r << "\n";
            }
            else if (args[0] == "wheel" && args.size() == 2) {
                int w = std::stoi(args[1]);
                int r = kmNet_mouse_wheel(w);
                std::cout << "Result: " << r << "\n";
            }
            else if (args[0] == "reboot") {
                int r = kmNet_reboot();
                std::cout << "Result: " << r << "\n";
                initialized = false;
            }
            else if (args[0] == "mouseall" && args.size() == 5) {
                int btn = std::stoi(args[1]);
                int mx = std::stoi(args[2]);
                int my = std::stoi(args[3]);
                int wh = std::stoi(args[4]);
                int r = kmNet_mouse_all(btn, mx, my, wh);
                std::cout << "Result: " << r << "\n";
            }
            else if (args[0] == "auto" && args.size() == 4) {
                int x = std::stoi(args[1]);
                int y = std::stoi(args[2]);
                int ms = std::stoi(args[3]);
                int r = kmNet_mouse_move_auto(x, y, ms);
                std::cout << "Result: " << r << "\n";
            }
            else if (args[0] == "bezier" && args.size() == 8) {
                int x = std::stoi(args[1]);
                int y = std::stoi(args[2]);
                int m = std::stoi(args[3]);
                int x1 = std::stoi(args[4]);
                int y1 = std::stoi(args[5]);
                int x2 = std::stoi(args[6]);
                int y2 = std::stoi(args[7]);
                int r = kmNet_mouse_move_beizer(x, y, m, x1, y1, x2, y2);
                std::cout << "Result: " << r << "\n";
            }
            else if (args[0] == "keydown" && args.size() == 2) {
                int vk = std::stoi(args[1]);
                int r = kmNet_keydown(vk);
                std::cout << "Result: " << r << "\n";
            }
            else if (args[0] == "keyup" && args.size() == 2) {
                int vk = std::stoi(args[1]);
                int r = kmNet_keyup(vk);
                std::cout << "Result: " << r << "\n";
            }
            else if (args[0] == "monitor" && args.size() == 2) {
                int en = std::stoi(args[1]);
                int r = kmNet_monitor(en);
                std::cout << "Result: " << r << "\n";
            }
            else if (args[0] == "monleft") {
                int st = kmNet_monitor_mouse_left();
                if (st < 0) std::cout << "Not monitoring\n";
                else std::cout << "Left pressed? " << st << "\n";
            }
            else if (args[0] == "monmiddle") {
                int st = kmNet_monitor_mouse_middle();
                if (st < 0) std::cout << "Not monitoring\n";
                else std::cout << "Middle pressed? " << st << "\n";
            }
            else if (args[0] == "monright") {
                int st = kmNet_monitor_mouse_right();
                if (st < 0) std::cout << "Not monitoring\n";
                else std::cout << "Right pressed? " << st << "\n";
            }
            else if (args[0] == "monside1") {
                int st = kmNet_monitor_mouse_side1();
                if (st < 0) std::cout << "Not monitoring\n";
                else std::cout << "Side1 pressed? " << st << "\n";
            }
            else if (args[0] == "monside2") {
                int st = kmNet_monitor_mouse_side2();
                if (st < 0) std::cout << "Not monitoring\n";
                else std::cout << "Side2 pressed? " << st << "\n";
            }
            else if (args[0] == "monkey" && args.size() == 2) {
                int vk = std::stoi(args[1]);
                int st = kmNet_monitor_keyboard((short)vk);
                if (st < 0) std::cout << "Not monitoring\n";
                else     std::cout << "Key " << vk << " pressed? " << st << "\n";
            }
            else if (args[0] == "mask_left" && args.size() == 2) {
                int en = std::stoi(args[1]);
                int r = kmNet_mask_mouse_left(en);
                std::cout << "Result: " << r << "\n";
            }
            else if (args[0] == "mask_right" && args.size() == 2) {
                int en = std::stoi(args[1]);
                int r = kmNet_mask_mouse_right(en);
                std::cout << "Result: " << r << "\n";
            }
            else if (args[0] == "mask_middle" && args.size() == 2) {
                int en = std::stoi(args[1]);
                int r = kmNet_mask_mouse_middle(en);
                std::cout << "Result: " << r << "\n";
            }
            else if (args[0] == "mask_side1" && args.size() == 2) {
                int en = std::stoi(args[1]);
                int r = kmNet_mask_mouse_side1(en);
                std::cout << "Result: " << r << "\n";
            }
            else if (args[0] == "mask_side2" && args.size() == 2) {
                int en = std::stoi(args[1]);
                int r = kmNet_mask_mouse_side2(en);
                std::cout << "Result: " << r << "\n";
            }
            else if (args[0] == "mask_x" && args.size() == 2) {
                int en = std::stoi(args[1]);
                int r = kmNet_mask_mouse_x(en);
                std::cout << "Result: " << r << "\n";
            }
            else if (args[0] == "mask_y" && args.size() == 2) {
                int en = std::stoi(args[1]);
                int r = kmNet_mask_mouse_y(en);
                std::cout << "Result: " << r << "\n";
            }
            else if (args[0] == "mask_wheel" && args.size() == 2) {
                int en = std::stoi(args[1]);
                int r = kmNet_mask_mouse_wheel(en);
                std::cout << "Result: " << r << "\n";
            }
            else if (args[0] == "mask_keyboard" && args.size() == 2) {
                int vk = std::stoi(args[1]);
                int r = kmNet_mask_keyboard((short)vk);
                std::cout << "Result: " << r << "\n";
            }
            else if (args[0] == "unmask_keyboard" && args.size() == 2) {
                int vk = std::stoi(args[1]);
                int r = kmNet_unmask_keyboard((short)vk);
                std::cout << "Result: " << r << "\n";
            }
            else if (args[0] == "unmask_all") {
                int r = kmNet_unmask_all();
                std::cout << "Result: " << r << "\n";
            }
            else if (args[0] == "setconfig" && args.size() == 3) {
                unsigned short prt = (unsigned short)std::stoi(args[2]);
                int r = kmNet_setconfig((char*)args[1].c_str(), prt);
                std::cout << "Result: " << r << "\n";
            }
            else if (args[0] == "setvidpid" && args.size() == 3) {
                unsigned short vid = (unsigned short)std::stoi(args[1]);
                unsigned short pid = (unsigned short)std::stoi(args[2]);
                int r = kmNet_setvidpid(vid, pid);
                std::cout << "Result: " << r << "\n";
            }
            else if (args[0] == "debug" && args.size() == 3) {
                short prt = (short)std::stoi(args[1]);
                char en = (char)std::stoi(args[2]);
                int r = kmNet_debug(prt, en);
                std::cout << "Result: " << r << "\n";
            }
            else {
                std::cout << "Invalid command. type 'help' for usage.\n";
            }
        }
        catch (const std::exception& e) {
            std::cout << "Error: " << e.what() << "\n";
        }
    }

    return 0;
}
