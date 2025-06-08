# modules/commands.py

from enum import Enum

class Command(Enum):
    GET_BAUD_RATE       = 0xA4
    SET_BAUD_RATE       = 0xA5
    GET_DEV_LOG         = 0xA6
    SET_DEV_LOG         = 0xA7
    LOG_HOST_TOGGLE     = 0x96
    AIO_CONNECTED       = 0xA8
    REQUEST_DEVICE_MAKE = 0xA9
    REQUEST_DEVICE_MODEL= 0xAA
    RESET               = 0x81
    DEBUG_LOG_REPONSE   = 0x5B 

