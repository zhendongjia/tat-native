#pragma once
#include "filters.h"
#include "search.h"

// Optional target reports hits of a single rule, with all preceding captures
// still evaluated. Used for A..Z navigation.
SearchResult evaluate(const LogData &data, const QList<Rule> &rules,
                      const QHash<int,quint8> &markers, const std::atomic_bool &stop,
                      int target = -1);
