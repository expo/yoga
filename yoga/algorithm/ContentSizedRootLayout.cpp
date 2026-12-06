/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <yoga/algorithm/CalculateLayoutCache.h>
#include <yoga/algorithm/ContentSizedRootLayout.h>

namespace facebook::yoga {

// Clears the flex bases stored in `node`'s children that depend on its width,
// so that its next flex-basis computation does not reuse them: a percentage
// flex basis in a row, and percentage padding, which resolves against the
// width on either axis
static void clearWidthDependentFlexBases(yoga::Node* const node) {
  const bool isMainAxisRow = isRow(node->style().flexDirection());
  for (const auto child : node->getLayoutChildren()) {
    const auto& style = child->style();
    if ((isMainAxisRow && style.flexBasis().isPercent()) ||
        style.hasPercentPadding()) {
      child->setLayoutComputedFlexBasis(FloatOptional{});
    }
  }
}

// Clones the children of `node` that another tree shares, and the children of
// its display: contents children, which its flex-basis loop visits as its own
static void cloneLayoutChildrenIfNeeded(yoga::Node* const node) {
  node->cloneChildrenIfNeeded();
  for (const auto child : node->getChildren()) {
    if (child->style().display() == Display::Contents) {
      cloneLayoutChildrenIfNeeded(child);
    }
  }
}

// Runs one pass of a content-sized root's layout. The pass computes the flex
// bases that depend on the root's width afresh, while an ordinary request may
// reuse stored ones, so the pass caches its result under its own width mode
// and the two never satisfy each other.
static bool calculateContentSizedRootPass(
    yoga::Node* const node,
    const float availableWidth,
    const float availableHeight,
    const Direction ownerDirection,
    const SizingMode widthSizingMode,
    const SizingMode heightSizingMode,
    const float ownerWidth,
    const float ownerHeight,
    const bool performLayout,
    LayoutData& layoutMarkerData,
    const uint32_t generationCount) {
  const SizingMode widthSizingModeKey =
      CachedMeasurement::contentSizedRootWidthMode(widthSizingMode);
  const bool hasDefiniteHeight =
      hasDefiniteHeightForLayout(node, heightSizingMode, ownerHeight);

  const CachedMeasurement* cachedResults = lookupCachedLayout(
      node,
      availableWidth,
      availableHeight,
      ownerDirection,
      widthSizingModeKey,
      heightSizingMode,
      ownerWidth,
      ownerHeight,
      hasDefiniteHeight,
      performLayout,
      layoutMarkerData,
      generationCount);

  if (cachedResults == nullptr) {
    // Clone the children first, as calculateLayoutImpl would, so that the clear
    // reaches no child that another tree shares. The clone callbacks then run
    // before calculateLayoutImpl writes the root's own layout fields.
    cloneLayoutChildrenIfNeeded(node);
    clearWidthDependentFlexBases(node);
    float passWidth = availableWidth;
    auto passWidthMode = widthSizingMode;
    while (const auto exactWidth = calculateLayoutImplForContentSizedRoot(
               node,
               passWidth,
               availableHeight,
               ownerDirection,
               passWidthMode,
               heightSizingMode,
               ownerWidth,
               ownerHeight,
               hasDefiniteHeight,
               performLayout,
               LayoutPassReason::kInitial,
               layoutMarkerData,
               1, // tree root (depth 0 incremented once)
               generationCount)) {
      passWidth = *exactWidth;
      passWidthMode = SizingMode::StretchFit;
    }
    // Clear the bases again, which hold this pass's width, so that the next
    // layout of the root resolves them against its own
    clearWidthDependentFlexBases(node);
    commitCachedLayout(
        node,
        availableWidth,
        availableHeight,
        ownerDirection,
        widthSizingModeKey,
        heightSizingMode,
        ownerWidth,
        ownerHeight,
        hasDefiniteHeight,
        performLayout,
        layoutMarkerData);
  }

  return finishLayoutPass(node, cachedResults, performLayout, generationCount);
}

bool hasChildWithPercentageOfWidth(const yoga::Node* const node) {
  for (const auto child : node->getLayoutChildren()) {
    const auto& style = child->style();
    if (style.display() != Display::None &&
        style.positionType() != PositionType::Absolute &&
        (style.resolvesAgainstOwnerWidth() ||
         style.hasPercentHorizontalPosition())) {
      return true;
    }
  }
  return false;
}

bool calculateContentSizedRootLayout(
    yoga::Node* const node,
    const float height,
    const Direction ownerDirection,
    const SizingMode heightSizingMode,
    const float ownerWidth,
    const float ownerHeight,
    LayoutData& markerData,
    const uint32_t generationCount) {
  calculateContentSizedRootPass(
      node,
      YGUndefined,
      height,
      ownerDirection,
      SizingMode::MaxContent,
      heightSizingMode,
      ownerWidth,
      ownerHeight,
      false,
      markerData,
      generationCount);
  const float width = node->getLayout().measuredDimension(Dimension::Width) +
      node->style().computeMarginForAxis(FlexDirection::Row, ownerWidth);
  return calculateContentSizedRootPass(
      node,
      width,
      height,
      ownerDirection,
      SizingMode::StretchFit,
      heightSizingMode,
      ownerWidth,
      ownerHeight,
      true,
      markerData,
      generationCount);
}

} // namespace facebook::yoga
