package info.cemu.cemu.settings.graphics

import androidx.compose.runtime.Composable
import androidx.compose.runtime.remember
import info.cemu.cemu.common.ui.components.Button
import info.cemu.cemu.common.ui.components.ScreenContent
import info.cemu.cemu.common.ui.components.SingleSelection
import info.cemu.cemu.common.ui.components.Toggle
import info.cemu.cemu.common.ui.localization.tr
import info.cemu.cemu.nativeinterface.NativeEmulation
import info.cemu.cemu.nativeinterface.NativeSettings

private val ScalingFilterChoices = listOf(
    NativeSettings.ScalingFilter.BILINEAR_FILTER,
    NativeSettings.ScalingFilter.BICUBIC_FILTER,
    NativeSettings.ScalingFilter.BICUBIC_HERMITE_FILTER,
    NativeSettings.ScalingFilter.NEAREST_NEIGHBOR_FILTER
)

@Composable
fun GraphicsSettingsScreen(navigateBack: () -> Unit, goToCustomDriversSettings: () -> Unit) {
    val supportsLoadingCustomDrivers = remember { NativeEmulation.supportsLoadingCustomDriver() }

    ScreenContent(
        appBarText = tr("Graphics settings"),
        navigateBack = navigateBack,
    ) {
        if (supportsLoadingCustomDrivers) {
            Button(
                label = tr("Custom drivers"),
                onClick = goToCustomDriversSettings
            )
        }
        Toggle(
            label = tr("Async shader compile"),
            description = tr("Enables async shader and pipeline compilation. Reduces stutter at the cost of objects not rendering for a short time.\nVulkan only"),
            initialCheckedState = NativeSettings::getAsyncShaderCompile,
            onCheckedChanged = NativeSettings::setAsyncShaderCompile,
        )
        Toggle(
            label = tr("Optimize shaders before the driver"),
            description = tr("Runs an extra optimization pass on every new shader. Turning it off makes new shaders compile faster on the CPU, which can reduce stutter on phones. The graphics driver still optimizes the shader. Applies to shaders compiled from now on; clear the shader cache to compare.\nVulkan only"),
            initialCheckedState = NativeSettings::getSpirvOptimizer,
            onCheckedChanged = NativeSettings::setSpirvOptimizer,
        )
        SingleSelection(
            label = tr("Turnip render mode"),
            initialChoice = NativeSettings::getTurnipRenderMode,
            onChoiceChanged = NativeSettings::setTurnipRenderMode,
            choiceToString = { turnipRenderModeToString(it) },
            choices = listOf(
                NativeSettings.TurnipRenderMode.AUTO,
                NativeSettings.TurnipRenderMode.SYSMEM,
                NativeSettings.TurnipRenderMode.GMEM
            ),
        )
        SingleSelection(
            label = tr("GPU work batch size"),
            initialChoice = NativeSettings::getSubmitBatch,
            onChoiceChanged = NativeSettings::setSubmitBatch,
            choiceToString = { submitBatchToString(it) },
            choices = listOf(300, 150, 75, 25),
        )
        SingleSelection(
            label = tr("VSync"),
            initialChoice = {
                when (val mode = NativeSettings.getVsyncMode()) {
                    NativeSettings.VSyncMode.OFF -> NativeSettings.VSyncMode.TRIPLE_BUFFERING
                    else -> mode
                }
            },
            onChoiceChanged = NativeSettings::setVsyncMode,
            choiceToString = { vsyncModeToString(it) },
            choices = listOf(
                NativeSettings.VSyncMode.TRIPLE_BUFFERING,
                NativeSettings.VSyncMode.DOUBLE_BUFFERING,
                NativeSettings.VSyncMode.MATCH_EMULATED_DISPLAY
            ),
        )
        Toggle(
            label = tr("Accurate barriers"),
            description = tr("Disabling the accurate barriers option will lead to flickering graphics but may improve performance. It is highly recommended to leave it turned on"),
            initialCheckedState = NativeSettings::getAccurateBarriers,
            onCheckedChanged = NativeSettings::setAccurateBarriers,
        )
        SingleSelection(
            label = tr("Fullscreen scaling"),
            initialChoice = NativeSettings::getFullscreenScaling,
            onChoiceChanged = NativeSettings::setFullscreenScaling,
            choiceToString = { fullscreenScalingModeToString(it) },
            choices = listOf(
                NativeSettings.FullscreenScaling.KEEP_ASPECT_RATIO,
                NativeSettings.FullscreenScaling.STRETCH
            ),
        )
        SingleSelection(
            label = tr("Upscale filter"),
            initialChoice = NativeSettings::getUpscalingFilter,
            onChoiceChanged = NativeSettings::setUpscalingFilter,
            choiceToString = { scalingFilterToString(it) },
            choices = ScalingFilterChoices,
        )
        SingleSelection(
            label = tr("Downscale filter"),
            initialChoice = NativeSettings::getDownscalingFilter,
            onChoiceChanged = NativeSettings::setDownscalingFilter,
            choiceToString = { scalingFilterToString(it) },
            choices = ScalingFilterChoices,
        )
    }
}

private fun submitBatchToString(groups: Int) = when (groups) {
    300 -> tr("300 draw groups (upstream Cemu)")
    150 -> tr("150 draw groups")
    75 -> tr("75 draw groups (recommended)")
    25 -> tr("25 draw groups (GPU starts soonest)")
    else -> tr("{0} draw groups", groups)
}

private fun turnipRenderModeToString(mode: Int) = when (mode) {
    NativeSettings.TurnipRenderMode.AUTO -> tr("Driver decides")
    NativeSettings.TurnipRenderMode.SYSMEM -> tr("Direct to memory (sysmem)")
    NativeSettings.TurnipRenderMode.GMEM -> tr("Tile memory (gmem)")
    else -> throw IllegalArgumentException("Invalid Turnip render mode: $mode")
}

private fun scalingFilterToString(scalingFilter: Int) = when (scalingFilter) {
    NativeSettings.ScalingFilter.BILINEAR_FILTER -> tr("Bilinear")
    NativeSettings.ScalingFilter.BICUBIC_FILTER -> tr("Bicubic")
    NativeSettings.ScalingFilter.BICUBIC_HERMITE_FILTER -> tr("Hermite")
    NativeSettings.ScalingFilter.NEAREST_NEIGHBOR_FILTER -> tr("Nearest neighbor")
    else -> throw IllegalArgumentException("Invalid scaling filter:  $scalingFilter")
}

private fun vsyncModeToString(vsyncMode: Int) = when (vsyncMode) {
    NativeSettings.VSyncMode.OFF, NativeSettings.VSyncMode.TRIPLE_BUFFERING -> tr("Off / Triple buffering (default)")
    NativeSettings.VSyncMode.DOUBLE_BUFFERING -> tr("Double buffering")
    NativeSettings.VSyncMode.MATCH_EMULATED_DISPLAY -> tr("Match emulated display")
    else -> throw IllegalArgumentException("Invalid vsync mode: $vsyncMode")
}

private fun fullscreenScalingModeToString(fullscreenScaling: Int) = when (fullscreenScaling) {
    NativeSettings.FullscreenScaling.KEEP_ASPECT_RATIO -> tr("Keep aspect ratio")
    NativeSettings.FullscreenScaling.STRETCH -> tr("Stretch")
    else -> throw IllegalArgumentException("Invalid fullscreen scaling mode:  $fullscreenScaling")
}