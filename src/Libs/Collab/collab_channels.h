#pragma once

#include "Libs/Net/net_types.h"

#include <QStringList>
#include <QVector>

/// Общие параметры каналов и возможностей серверов Collab.
namespace CollabDefaults {

QVector<ChannelSpec> defaultChannelSpecs();
QStringList defaultCollabFeatures();

} // namespace CollabDefaults
