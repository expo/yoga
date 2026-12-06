/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <cstdint>
#include <optional>

#include <yoga/algorithm/SizingMode.h>
#include <yoga/enums/Direction.h>
#include <yoga/event/event.h>
#include <yoga/node/Node.h>

namespace facebook::yoga {

// Run calculateLayoutImpl without a cache lookup for a content-sized root pass,
// returning the optional exact width for a content-sized row continuation.
std::optional<float> calculateLayoutImplForContentSizedRoot(
    yoga::Node* node,
    float availableWidth,
    float availableHeight,
    Direction ownerDirection,
    SizingMode widthSizingMode,
    SizingMode heightSizingMode,
    float ownerWidth,
    float ownerHeight,
    bool hasDefiniteHeight,
    bool performLayout,
    LayoutPassReason reason,
    LayoutData& layoutMarkerData,
    uint32_t depth,
    uint32_t generationCount);

// Whether an in-flow child of `node` has a size, margin, padding or horizontal
// offset that is a percentage of the node's width.
bool hasChildWithPercentageOfWidth(const yoga::Node* node);

// Measure a content-sized root at max-content width, then lay it out at the
// measured width so its children's percentages resolve against that width.
// Each pass computes the children's flex bases that depend on the root's width
// afresh.
bool calculateContentSizedRootLayout(
    yoga::Node* node,
    float height,
    Direction ownerDirection,
    SizingMode heightSizingMode,
    float ownerWidth,
    float ownerHeight,
    LayoutData& markerData,
    uint32_t generationCount);

} // namespace facebook::yoga
