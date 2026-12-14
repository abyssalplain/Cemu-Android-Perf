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
            description = tr("Compiles new shaders in the background. Less stutter; new objects may pop in a moment late."),
            initialCheckedState = NativeSettings::getAsyncShaderCompile,
            onCheckedChanged = NativeSettings::setAsyncShaderCompile,
        )
        Toggle(
            label = tr("Optimize shaders before the driver"),
            description = tr("Extra shader optimization pass. Off: new shaders compile faster (less stutter); the driver still optimizes."),
            initialCheckedState = NativeSettings::getSpirvOptimizer,
            onCheckedChanged = NativeSettings::setSpirvOptimizer,
        )
        SingleSelection(
            label = tr("Turnip render mode"),
            description = tr("How the Turnip driver renders. Tile memory is usually fastest on Adreno."),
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
            description = tr("How much work is sent to the GPU at once. Smaller starts the GPU sooner; Automatic adapts."),
            initialChoice = NativeSettings::getSubmitBatch,
            onChoiceChanged = NativeSettings::setSubmitBatch,
            choiceToString = { submitBatchToString(it) },
            choices = listOf(0, 300, 150, 75, 25),
        )
        Toggle(
            label = tr("Framebuffer compression"),
            description = tr("GPU compresses rendered images: less GPU time and power. Turn off if colors look wrong. Applies at game start."),
            initialCheckedState = NativeSettings::getFramebufferCompression,
            onCheckedChanged = NativeSettings::setFramebufferCompression,
        )
        Toggle(
            label = tr("Don't wait for occlusion queries (experimental)"),
            description = tr("Faster in some games (e.g. BotW). Sun glare and lens flares may lag a frame."),
            initialCheckedState = NativeSettings::getSkipQuerySync,
            onCheckedChanged = NativeSettings::setSkipQuerySync,
        )
        Toggle(
            label = tr("Don't wait for texture readbacks (experimental)"),
            description = tr("Faster when the game waits on the GPU (e.g. BotW). The game sees some GPU results a frame late; may cause glitches."),
            initialCheckedState = NativeSettings::getSkipReadbackSync,
            onCheckedChanged = NativeSettings::setSkipReadbackSync,
        )
        Toggle(
            label = tr("Let the CPU run a frame ahead (experimental)"),
            description = tr("Can raise FPS when the GPU finishes frames late. Adds about one frame of input delay."),
            initialCheckedState = NativeSettings::getTwoFramesInFlight,
            onCheckedChanged = NativeSettings::setTwoFramesInFlight,
        )
        Toggle(
            label = tr("Clear images inside render passes (experimental)"),
            description = tr("Saves GPU memory traffic on tile-based GPUs like Adreno. Same picture; turn off if anything looks wrong."),
            initialCheckedState = NativeSettings::getFoldClears,
            onCheckedChanged = NativeSettings::setFoldClears,
        )
        Toggle(
            label = tr("CPU: direct jumps between translated code (experimental)"),
            description = tr("Translated game functions call each other directly instead of through a lookup table. Takes effect at the next game start; turn off if a game crashes or freezes."),
            initialCheckedState = NativeSettings::getDirectJumps,
            onCheckedChanged = NativeSettings::setDirectJumps,
        )
        SingleSelection(
            label = tr("VSync"),
            description = tr("Triple buffering: smooth, no waiting. Match emulated display: steady pacing, best at 120 Hz."),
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
            description = tr("Keep on. Off can be faster but causes flickering graphics."),
            initialCheckedState = NativeSettings::getAccurateBarriers,
            onCheckedChanged = NativeSettings::setAccurateBarriers,
        )
        SingleSelection(
            label = tr("Fullscreen scaling"),
            description = tr("Keep the game's shape or fill the screen."),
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
            description = tr("How the image is smoothed when enlarged to the screen."),
            initialChoice = NativeSettings::getUpscalingFilter,
            onChoiceChanged = NativeSettings::setUpscalingFilter,
            choiceToString = { scalingFilterToString(it) },
            choices = ScalingFilterChoices,
        )
        SingleSelection(
            label = tr("Downscale filter"),
            description = tr("How the image is smoothed when shrunk to the screen."),
            initialChoice = NativeSettings::getDownscalingFilter,
            onChoiceChanged = NativeSettings::setDownscalingFilter,
            choiceToString = { scalingFilterToString(it) },
            choices = ScalingFilterChoices,
        )
    }
}

private fun submitBatchToString(groups: Int) = when (groups) {
    0 -> tr("Automatic (when the GPU runs low)")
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