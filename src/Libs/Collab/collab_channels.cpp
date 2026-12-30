#include "Libs/Collab/collab_channels.h"

QVector<ChannelSpec> CollabDefaults::defaultChannelSpecs() {
  return {
    { 0, QStringLiteral("control"), Reliability::ReliableOrdered, 64 * 1024 },
    { 1, QStringLiteral("document"), Reliability::ReliableOrdered, 256 * 1024 },
    { 2, QStringLiteral("assets"), Reliability::Reliable, 64 * 1024 },
    { 7, QStringLiteral("presence"), Reliability::Unreliable, 16 * 1024 },
  };
}

QStringList CollabDefaults::defaultCollabFeatures() {
  return {
    QStringLiteral("doc.text"),
    QStringLiteral("doc.whiteboard"),
    QStringLiteral("doc.chat"),
    QStringLiteral("media.assets"),
    QStringLiteral("collab.e2e.v1"),
  };
}
