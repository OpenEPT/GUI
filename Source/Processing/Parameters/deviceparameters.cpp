#include "deviceparameters.h"
#include "clpparamdefs.h"

DeviceParameters::DeviceParameters(QObject *parent)
    : ParameterStore(DeviceParamDefs::defaultGroupMeta(),
                     DeviceParamDefs::defaultSubGroupMeta(),
                     DeviceParamDefs::defaultParams(),
                     parent)
{
}

DeviceParameters::DeviceParameters(Variant variant, QObject *parent)
    : ParameterStore(variant == CLP ? CLPParamDefs::defaultGroupMeta()
                                     : DeviceParamDefs::defaultGroupMeta(),
                     variant == CLP ? CLPParamDefs::defaultSubGroupMeta()
                                     : DeviceParamDefs::defaultSubGroupMeta(),
                     variant == CLP ? CLPParamDefs::defaultParams()
                                     : DeviceParamDefs::defaultParams(),
                     parent)
{
}
