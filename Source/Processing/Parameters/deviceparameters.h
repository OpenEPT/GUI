#ifndef DEVICEPARAMETERS_H
#define DEVICEPARAMETERS_H

#include "parameterstore.h"
#include "deviceparamdefs.h"

class DeviceParameters : public ParameterStore
{
    Q_OBJECT

public:
    /*
     * Variant selects which parameter definition set populates the store:
     *  - Full: the complete EPP parameter set (DeviceParamDefs).
     *  - CLP : the reduced CLP advance-options set (CLPParamDefs).
     */
    enum Variant
    {
        Full = 0,
        CLP
    };

    explicit DeviceParameters(QObject *parent = nullptr);
    explicit DeviceParameters(Variant variant, QObject *parent = nullptr);
};

#endif // DEVICEPARAMETERS_H
