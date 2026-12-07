#include "clpparamdefs.h"
#include "deviceparamdefs.h"

namespace CLPParamDefs
{

QList<Params::GroupMeta> defaultGroupMeta()
{
    return {
        {
            DeviceParamDefs::DeviceConfig,
            "Device Configuration",
            "Parameters stored on the device or directly related to device setup.",
            0
        },
        {
            DeviceParamDefs::RuntimeState,
            "Runtime State",
            "Dynamic parameters updated during execution.",
            1
        }
    };
}

QList<Params::SubGroupMeta> defaultSubGroupMeta()
{
    return {
        {
            DeviceParamDefs::General,
            "General",
            "General device parameters.",
            0
        },
        {
            DeviceParamDefs::Network,
            "Network",
            "IP addresses, ports and communication endpoints.",
            1
        },
        {
            DeviceParamDefs::Stream,
            "Stream",
            "Streaming service parameters.",
            2
        },
        {
            DeviceParamDefs::ADC,
            "ADC",
            "Sampling configuration.",
            3
        },
        {
            DeviceParamDefs::Calibration,
            "Calibration",
            "Application-side parameters used for calibration",
            4
        },
        {
            DeviceParamDefs::FileStorage,
            "File Storage",
            "Application-side file saving parameters.",
            5
        }
    };
}

QList<Params::Param> defaultParams()
{
    return {
        {
            {
                "deviceName",
                "Device Name",
                "User-defined device name.",
                "",
                DeviceParamDefs::DeviceConfig,
                DeviceParamDefs::General,
                Params::Access::ReadWrite,
                Params::Storage::LoadSave,
                Params::Target::Device,
                "",
                QVariant(),
                QVariant(),
                {},
                true,
                0
            },
            "",
            false
        },
        {
            {
                "deviceSerial",
                "Serial Number",
                "Device Serial Number",
                "",
                DeviceParamDefs::DeviceConfig,
                DeviceParamDefs::General,
                Params::Access::ReadOnly,
                Params::Storage::LoadSave,
                Params::Target::Device,
                {},
                {},
                {},
                {},
                true,
                1
            },
            "",
            false
        },
        {
            {
                "fwVersion",
                "Firmware Version",
                "Device Firmware Version",
                "",
                DeviceParamDefs::DeviceConfig,
                DeviceParamDefs::General,
                Params::Access::ReadOnly,
                Params::Storage::LoadSave,
                Params::Target::Device,
                {},
                {},
                {},
                {},
                true,
                2
            },
            "",
            false
        },
        {
            {
                "deviceNetmask",
                "Device Netmask",
                "Subnet mask used by the device.",
                "",
                DeviceParamDefs::DeviceConfig,
                DeviceParamDefs::Network,
                Params::Access::ReadOnly,
                Params::Storage::LoadSave,
                Params::Target::Device,
                "255.255.255.0",
                QVariant(),
                QVariant(),
                {},
                true,
                3
            },
            "255.255.255.0",
            false
        },
        {
            {
                "deviceGateway",
                "Device Gateway",
                "Default gateway used by the device.",
                "",
                DeviceParamDefs::DeviceConfig,
                DeviceParamDefs::Network,
                Params::Access::ReadOnly,
                Params::Storage::LoadSave,
                Params::Target::Device,
                "192.168.1.1",
                QVariant(),
                QVariant(),
                {},
                true,
                4
            },
            "192.168.1.1",
            false
        },
        {
            {
                "controlPort",
                "Control Port",
                "TCP port used for the control link.",
                "",
                DeviceParamDefs::DeviceConfig,
                DeviceParamDefs::Network,
                Params::Access::ReadOnly,
                Params::Storage::LoadSave,
                Params::Target::Device,
                0,
                0,
                65535,
                {},
                true,
                5
            },
            0,
            false
        },
        {
            {
                "statusLinkPort",
                "Status Link Port",
                "Local port used for receiving device status messages.",
                "",
                DeviceParamDefs::DeviceConfig,
                DeviceParamDefs::Network,
                Params::Access::ReadOnly,
                Params::Storage::LoadSave,
                Params::Target::Device,
                8818,
                0,
                65535,
                {},
                true,
                6
            },
            0,
            false
        },
        {
            {
                "wifiMode",
                "RF Mode",
                "Radio mode: AP (the device creates its own network) or T (transmitter: it joins a router). Takes effect on the next restart.",
                "",
                DeviceParamDefs::DeviceConfig,
                DeviceParamDefs::Network,
                Params::Access::ReadWrite,
                Params::Storage::LoadSave,
                Params::Target::Device,
                "AP",
                QVariant(),
                QVariant(),
                {"AP", "T"},
                true,
                7,
                Params::Editor::ComboBox
            },
            "AP",
            false
        },
        {
            {
                "apSsid",
                "AP SSID",
                "Access-point network name (device name on WiFi in AP mode).",
                "",
                DeviceParamDefs::DeviceConfig,
                DeviceParamDefs::Network,
                Params::Access::ReadWrite,
                Params::Storage::LoadSave,
                Params::Target::Device,
                "",
                QVariant(),
                QVariant(),
                {},
                true,
                8
            },
            "",
            false
        },
        {
            {
                "apIp",
                "AP IP Address",
                "Access-point IP address (used in AP mode).",
                "",
                DeviceParamDefs::DeviceConfig,
                DeviceParamDefs::Network,
                Params::Access::ReadWrite,
                Params::Storage::LoadSave,
                Params::Target::Device,
                "192.168.4.1",
                QVariant(),
                QVariant(),
                {},
                true,
                9
            },
            "192.168.4.1",
            false
        },
        {
            {
                "staSsid",
                "Transmitter SSID",
                "Network (router) SSID to join in transmitter mode.",
                "",
                DeviceParamDefs::DeviceConfig,
                DeviceParamDefs::Network,
                Params::Access::ReadWrite,
                Params::Storage::LoadSave,
                Params::Target::Device,
                "",
                QVariant(),
                QVariant(),
                {},
                true,
                10
            },
            "",
            false
        },
        {
            {
                "staPass",
                "Transmitter Password",
                "Network (router) password to use in transmitter mode.",
                "",
                DeviceParamDefs::DeviceConfig,
                DeviceParamDefs::Network,
                Params::Access::ReadWrite,
                Params::Storage::LoadSave,
                Params::Target::Device,
                "",
                QVariant(),
                QVariant(),
                {},
                true,
                11
            },
            "",
            false
        },
        {
            {
                "samplingPeriod",
                "Sampling Period",
                "Stream sampling period configured on the device.",
                "ms",
                DeviceParamDefs::DeviceConfig,
                DeviceParamDefs::ADC,
                Params::Access::ReadWrite,
                Params::Storage::LoadSave,
                Params::Target::Device,
                1000,
                0,
                QVariant(),
                {},
                true,
                7
            },
            1000,
            true
        },
        {
            {
                "transmissionPeriod",
                "Transmission Period",
                "Samples are buffered for this period and sent as one batch.",
                "ms",
                DeviceParamDefs::DeviceConfig,
                DeviceParamDefs::ADC,
                Params::Access::ReadWrite,
                Params::Storage::LoadSave,
                Params::Target::Device,
                1000,
                0,
                QVariant(),
                {},
                true,
                7
            },
            1000,
            true
        },
        {
            {
                "adcVRef",
                "ADC Voltage Ref",
                "ADC Voltage Reference voltage",
                "V",
                DeviceParamDefs::DeviceConfig,
                DeviceParamDefs::Calibration,
                Params::Access::ReadOnly,
                Params::Storage::SaveOnly,
                Params::Target::Device,
                {},
                {},
                {},
                {},
                true,
                8
            },
            0,
            false
        },
        {
            {
                "adcVOff",
                "ADC Voltage Offset",
                "ADC Voltage Offset used during processing on host side",
                "V",
                DeviceParamDefs::DeviceConfig,
                DeviceParamDefs::Calibration,
                Params::Access::ReadOnly,
                Params::Storage::SaveOnly,
                Params::Target::Device,
                {},
                {},
                {},
                {},
                true,
                9
            },
            0,
            false
        },
        {
            {
                "adcVCor",
                "ADC Voltage Correction",
                "ADC Voltage Correction used during processing on host side",
                "",
                DeviceParamDefs::DeviceConfig,
                DeviceParamDefs::Calibration,
                Params::Access::ReadOnly,
                Params::Storage::SaveOnly,
                Params::Target::Device,
                {},
                {},
                {},
                {},
                true,
                10
            },
            0,
            false
        },
        {
            {
                "adcVCOffset",
                "ADC Voltage Current offset",
                "Voltage offset for bidirectional measurement",
                "V",
                DeviceParamDefs::DeviceConfig,
                DeviceParamDefs::Calibration,
                Params::Access::ReadOnly,
                Params::Storage::SaveOnly,
                Params::Target::Device,
                {},
                {},
                {},
                {},
                true,
                11
            },
            0,
            false
        },
        {
            {
                "adcCCor",
                "Current Correction",
                "Current correction",
                "",
                DeviceParamDefs::DeviceConfig,
                DeviceParamDefs::Calibration,
                Params::Access::ReadOnly,
                Params::Storage::SaveOnly,
                Params::Target::Device,
                {},
                {},
                {},
                {},
                true,
                12
            },
            0,
            false
        },
        {
            {
                "loadDacOffset",
                "Load DAC Offset",
                "Offset added to the requested load current before it is converted to a DAC voltage, compensates the DAC offset circuit",
                "mA",
                DeviceParamDefs::DeviceConfig,
                DeviceParamDefs::Calibration,
                Params::Access::ReadOnly,
                Params::Storage::SaveOnly,
                Params::Target::Device,
                {},
                {},
                {},
                {},
                true,
                13
            },
            0,
            false
        },
        {
            {
                "loadDacCor",
                "Load DAC Correction",
                "Requested load current is multiplied with this factor before the DAC offset is added, compensates gain of the load hardware",
                "",
                DeviceParamDefs::DeviceConfig,
                DeviceParamDefs::Calibration,
                Params::Access::ReadOnly,
                Params::Storage::SaveOnly,
                Params::Target::Device,
                {},
                {},
                {},
                {},
                true,
                14
            },
            0,
            false
        },
        {
            {
                "shuntValue",
                "Current Sensing Shunt",
                "Current Sensing Shunt",
                "Ohm",
                DeviceParamDefs::DeviceConfig,
                DeviceParamDefs::Calibration,
                Params::Access::ReadOnly,
                Params::Storage::SaveOnly,
                Params::Target::Device,
                {},
                {},
                {},
                {},
                true,
                15
            },
            0,
            false
        },
        {
            {
                "gainValue",
                "OP Amplifier Gain",
                "Current Operational Amplifier Gain",
                "",
                DeviceParamDefs::DeviceConfig,
                DeviceParamDefs::Calibration,
                Params::Access::ReadOnly,
                Params::Storage::SaveOnly,
                Params::Target::Device,
                {},
                {},
                {},
                {},
                true,
                16
            },
            0,
            false
        },
        {
            {
                "bdSize",
                "EEPROM Memory size",
                "Non Volatile memory size",
                "",
                DeviceParamDefs::DeviceConfig,
                DeviceParamDefs::FileStorage,
                Params::Access::ReadOnly,
                Params::Storage::None,
                Params::Target::Device,
                {},
                {},
                {},
                {},
                true,
                17
            },
            0,
            false
        },
        {
            {
                "fsPresent",
                "File System Mounted",
                "File System Mounted",
                "",
                DeviceParamDefs::DeviceConfig,
                DeviceParamDefs::FileStorage,
                Params::Access::ReadOnly,
                Params::Storage::None,
                Params::Target::Device,
                false,
                QVariant(),
                QVariant(),
                {"false", "true"},
                true,
                18
            },
            0,
            false
        },
        {
            {
                "streamId",
                "Stream ID",
                "Runtime stream identifier created by the device.",
                "",
                DeviceParamDefs::RuntimeState,
                DeviceParamDefs::Stream,
                Params::Access::RuntimeOnly,
                Params::Storage::None,
                Params::Target::Runtime,
                -1,
                QVariant(),
                QVariant(),
                {},
                true,
                19
            },
            -1,
            false
        },
        {
            /* Not shown in the advance-options tabs (ApplicationConfig has no
             * GroupMeta, same as EPP). Kept in the store because the main CLP
             * window's "Max Num of Packets" field reads/writes it. */
            {
                "maxNumberOfBuffers",
                "Max Number of Buffers",
                "Number of stream packets accumulated before one plot update.",
                "",
                DeviceParamDefs::ApplicationConfig,
                DeviceParamDefs::Processing,
                Params::Access::ReadWrite,
                Params::Storage::LoadSave,
                Params::Target::Application,
                1,
                1,
                QVariant(),
                {},
                true,
                20
            },
            1,
            true
        }
    };
}

}
