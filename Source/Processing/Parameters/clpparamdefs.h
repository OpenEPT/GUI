#ifndef CLPPARAMDEFS_H
#define CLPPARAMDEFS_H

#include "parameterdefs.h"

/*
 * CLP-specific parameter definitions.
 *
 * The CLP advance-options window reuses the shared ConfigurationWnd, which is
 * generic over a ParameterStore. To give the CLP a reduced set of settings
 * (without touching the EPP definitions in DeviceParamDefs), this namespace
 * provides a curated subset. Group and subgroup identifiers are intentionally
 * reused from DeviceParamDefs so the ConfigurationWnd special-casing (e.g. the
 * File Storage memory widget) and all downstream command wiring keep working.
 *
 * Kept: Device name, Serial Number, Firmware Version, Gateway, Netmask,
 *       Control Port, Status Link Port, Sampling Period (in ms), Calibration,
 *       File Storage and the runtime Stream ID.
 */
namespace CLPParamDefs
{
    QList<Params::GroupMeta> defaultGroupMeta();
    QList<Params::SubGroupMeta> defaultSubGroupMeta();
    QList<Params::Param> defaultParams();
}

#endif // CLPPARAMDEFS_H
