/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <algorithm>

#include <yoga/algorithm/Cache.h>
#include <yoga/algorithm/FlexDirection.h>
#include <yoga/algorithm/SizingMode.h>
#include <yoga/event/event.h>
#include <yoga/node/Node.h>
#include <yoga/numeric/Comparison.h>

namespace facebook::yoga {

// Whether the exact height `node` is laid out at is the main size of an item
// that is not definite: the container is a column whose own height is
// indefinite, and the item has no definite height, no definite flex basis
// (css-flexbox-1 §9.8) and no aspect ratio to take a height from its width.
// Yoga's `flex: <number>` is not a definite flex basis here: it stands for the
// web's, whose basis is `0%`, which an indefinite container cannot resolve.
static bool isIndefiniteMainSizeOfColumnItem(
    const yoga::Node* const node,
    const float ownerHeight) {
  if (yoga::isDefined(ownerHeight)) {
    return false;
  }
  auto owner = node->getOwner();
  while (owner != nullptr && owner->style().display() == Display::Contents) {
    owner = owner->getOwner();
  }
  return owner != nullptr && isColumn(owner->style().flexDirection()) &&
      node->getProcessedDimension(Dimension::Height)
          .resolve(ownerHeight)
          .isUndefined() &&
      node->style().flexBasis().resolve(ownerHeight).isUndefined() &&
      node->style().aspectRatio().isUndefined();
}

// Whether the node's height is definite, so that its children's percentage
// heights resolve against it: the node is laid out at an exact height, which
// is its own definite height, its stretched cross size, or its flexed main
// size if that is definite (css-flexbox-1 §9.8).
static bool hasDefiniteHeightForLayout(
    const yoga::Node* const node,
    const SizingMode heightSizingMode,
    const float ownerHeight) {
  return node->hasErrata(Errata::PercentHeightAgainstIndefiniteOwner) ||
      (heightSizingMode == SizingMode::StretchFit &&
       !isIndefiniteMainSizeOfColumnItem(node, ownerHeight));
}

// Whether what an earlier layout cached for `node` no longer holds: the node or
// a descendant changed and has not been visited in this layout yet, or its
// config or the direction it inherits changed.
static bool isCacheStale(
    const yoga::Node* const node,
    const Direction ownerDirection,
    const uint32_t generationCount) {
  const LayoutResults& layout = node->getLayout();
  return (node->isDirty() && layout.generationCount != generationCount) ||
      layout.configVersion != node->getConfig()->getVersion() ||
      layout.lastOwnerDirection != ownerDirection;
}

// A cached result holds only for the owner size it was computed against when
// the node's style resolves a percentage against that size. If the node has
// children, it also holds only while the node's height is as definite as it
// was, which their percentage heights depend on.
static bool isCachedForOwnerSize(
    const yoga::Node* const node,
    const CachedMeasurement& cachedMeasurement,
    const float ownerWidth,
    const float ownerHeight,
    const bool hasDefiniteHeight) {
  return (!node->style().resolvesAgainstOwnerWidth() ||
          yoga::inexactEquals(cachedMeasurement.ownerWidth, ownerWidth)) &&
      (!node->style().resolvesAgainstOwnerHeight() ||
       yoga::inexactEquals(cachedMeasurement.ownerHeight, ownerHeight)) &&
      (node->getChildCount() == 0 ||
       cachedMeasurement.hasDefiniteHeight == hasDefiniteHeight);
}

// Look up a cached layout or measurement for `node`, invalidating stale cache
// entries first. On hit, restores measured dimensions and updates hit counters.
static CachedMeasurement* lookupCachedLayout(
    yoga::Node* const node,
    const float availableWidth,
    const float availableHeight,
    const Direction ownerDirection,
    const SizingMode widthSizingModeKey,
    const SizingMode heightSizingMode,
    const float ownerWidth,
    const float ownerHeight,
    const bool hasDefiniteHeight,
    const bool performLayout,
    LayoutData& layoutMarkerData,
    const uint32_t generationCount) {
  LayoutResults* layout = &node->getLayout();
  CachedMeasurement* cachedResults = nullptr;

  const bool needToVisitNode =
      isCacheStale(node, ownerDirection, generationCount);

  if (needToVisitNode) {
    // Invalidate the cached results.
    layout->nextCachedMeasurementsIndex = 0;
    layout->cachedLayout.availableWidth = -1;
    layout->cachedLayout.availableHeight = -1;
    layout->cachedLayout.widthSizingMode = SizingMode::MaxContent;
    layout->cachedLayout.heightSizingMode = SizingMode::MaxContent;
    layout->cachedLayout.computedWidth = -1;
    layout->cachedLayout.computedHeight = -1;
    layout->cachedLayout.ownerWidth = -1;
    layout->cachedLayout.ownerHeight = -1;
    // A min-content size memoized earlier in this layout already reflects the
    // change.
    for (auto& minContentGeneration : layout->minContentGeneration) {
      if (minContentGeneration != generationCount) {
        minContentGeneration = 0;
      }
    }
  } else if (node->hasMeasureFunc()) {
    const float marginAxisRow =
        node->style().computeMarginForAxis(FlexDirection::Row, ownerWidth);
    const float marginAxisColumn =
        node->style().computeMarginForAxis(FlexDirection::Column, ownerWidth);

    // First, try to use the layout cache.
    if (canUseCachedMeasurement(
            widthSizingModeKey,
            availableWidth,
            heightSizingMode,
            availableHeight,
            layout->cachedLayout.widthSizingMode,
            layout->cachedLayout.availableWidth,
            layout->cachedLayout.heightSizingMode,
            layout->cachedLayout.availableHeight,
            layout->cachedLayout.computedWidth,
            layout->cachedLayout.computedHeight,
            marginAxisRow,
            marginAxisColumn,
            node->getConfig()) &&
        isCachedForOwnerSize(
            node,
            layout->cachedLayout,
            ownerWidth,
            ownerHeight,
            hasDefiniteHeight)) {
      cachedResults = &layout->cachedLayout;
    } else {
      // Try to use the measurement cache.
      for (size_t i = 0; i < layout->nextCachedMeasurementsIndex; i++) {
        if (canUseCachedMeasurement(
                widthSizingModeKey,
                availableWidth,
                heightSizingMode,
                availableHeight,
                layout->cachedMeasurements[i].widthSizingMode,
                layout->cachedMeasurements[i].availableWidth,
                layout->cachedMeasurements[i].heightSizingMode,
                layout->cachedMeasurements[i].availableHeight,
                layout->cachedMeasurements[i].computedWidth,
                layout->cachedMeasurements[i].computedHeight,
                marginAxisRow,
                marginAxisColumn,
                node->getConfig()) &&
            isCachedForOwnerSize(
                node,
                layout->cachedMeasurements[i],
                ownerWidth,
                ownerHeight,
                hasDefiniteHeight)) {
          cachedResults = &layout->cachedMeasurements[i];
          break;
        }
      }
    }
  } else if (performLayout) {
    if (layout->cachedLayout.widthSizingMode == widthSizingModeKey &&
        layout->cachedLayout.heightSizingMode == heightSizingMode &&
        yoga::inexactEquals(
            layout->cachedLayout.availableWidth, availableWidth) &&
        yoga::inexactEquals(
            layout->cachedLayout.availableHeight, availableHeight) &&
        isCachedForOwnerSize(
            node,
            layout->cachedLayout,
            ownerWidth,
            ownerHeight,
            hasDefiniteHeight)) {
      cachedResults = &layout->cachedLayout;
    }
  } else {
    for (uint32_t i = 0; i < layout->nextCachedMeasurementsIndex; i++) {
      auto& measurement = layout->cachedMeasurements[i];
      if (measurement.widthSizingMode == widthSizingModeKey &&
          measurement.heightSizingMode == heightSizingMode &&
          yoga::inexactEquals(measurement.availableWidth, availableWidth) &&
          yoga::inexactEquals(measurement.availableHeight, availableHeight) &&
          isCachedForOwnerSize(
              node, measurement, ownerWidth, ownerHeight, hasDefiniteHeight)) {
        cachedResults = &measurement;
        break;
      }
    }
  }

  if (cachedResults != nullptr) {
    layout->setMeasuredDimension(
        Dimension::Width, cachedResults->computedWidth);
    layout->setMeasuredDimension(
        Dimension::Height, cachedResults->computedHeight);

    (performLayout ? layoutMarkerData.cachedLayouts
                   : layoutMarkerData.cachedMeasures) += 1;
  }

  return cachedResults;
}

// Store a completed layout or measurement result in its final cache slot before
// NodeLayout is published.
static void commitCachedLayout(
    yoga::Node* const node,
    const float availableWidth,
    const float availableHeight,
    const Direction ownerDirection,
    const SizingMode widthSizingModeKey,
    const SizingMode heightSizingMode,
    const float ownerWidth,
    const float ownerHeight,
    const bool hasDefiniteHeight,
    const bool performLayout,
    LayoutData& layoutMarkerData) {
  LayoutResults* layout = &node->getLayout();
  layout->lastOwnerDirection = ownerDirection;
  layout->configVersion = node->getConfig()->getVersion();

  layoutMarkerData.maxMeasureCache = std::max(
      layoutMarkerData.maxMeasureCache,
      layout->nextCachedMeasurementsIndex + 1u);

  if (layout->nextCachedMeasurementsIndex ==
      LayoutResults::MaxCachedMeasurements) {
    layout->nextCachedMeasurementsIndex = 0;
  }

  CachedMeasurement* newCacheEntry = nullptr;
  if (performLayout) {
    // Use the single layout cache entry.
    newCacheEntry = &layout->cachedLayout;
  } else {
    // Allocate a new measurement cache entry.
    newCacheEntry =
        &layout->cachedMeasurements[layout->nextCachedMeasurementsIndex];
    layout->nextCachedMeasurementsIndex++;
  }

  newCacheEntry->availableWidth = availableWidth;
  newCacheEntry->availableHeight = availableHeight;
  newCacheEntry->widthSizingMode = widthSizingModeKey;
  newCacheEntry->heightSizingMode = heightSizingMode;
  newCacheEntry->computedWidth = layout->measuredDimension(Dimension::Width);
  newCacheEntry->computedHeight = layout->measuredDimension(Dimension::Height);
  newCacheEntry->ownerWidth = ownerWidth;
  newCacheEntry->ownerHeight = ownerHeight;
  newCacheEntry->hasDefiniteHeight = hasDefiniteHeight;
}

static bool finishLayoutPass(
    yoga::Node* const node,
    const CachedMeasurement* const cachedResults,
    const bool performLayout,
    const uint32_t generationCount) {
  LayoutResults* layout = &node->getLayout();
  if (performLayout) {
    node->setLayoutDimension(
        layout->measuredDimension(Dimension::Width), Dimension::Width);
    node->setLayoutDimension(
        layout->measuredDimension(Dimension::Height), Dimension::Height);

    node->setHasNewLayout(true);
    node->setDirty(false);
  }

  layout->generationCount = generationCount;

  LayoutType layoutType;
  if (performLayout) {
    layoutType = cachedResults == &layout->cachedLayout
        ? LayoutType::kCachedLayout
        : LayoutType::kLayout;
  } else {
    layoutType = cachedResults != nullptr ? LayoutType::kCachedMeasure
                                          : LayoutType::kMeasure;
  }
  Event::publish<Event::NodeLayout>(node, {layoutType});

  return cachedResults == nullptr;
}

} // namespace facebook::yoga
