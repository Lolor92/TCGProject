#pragma once

namespace TCGPresentationTiming
{
	/** Complete one-shot pulse used when a runtime status is applied or activates. */
	inline constexpr float StatusBadgeImpactDurationSeconds = 1.5f;

	/** Readable one-shot confirmation used whenever a visible combat stat changes. */
	inline constexpr float StatChangePulseDurationSeconds = 0.75f;

	/** Shared point where the two battle cards meet and authoritative damage lands. */
	inline constexpr float BattleImpactNormalizedTime = 0.48f;
	/** Fixed centre gap at impact, keeping near and long-range attacks equally close. */
	inline constexpr float BattleAttackImpactStopDistance = 468.0f;
	/** Fade used to clear and restore the center command strip around a battle. */
	inline constexpr float BattlePhaseStripFadeDurationSeconds = 0.20f;

	/** Complete broken-glass death beat before graveyard travel begins. */
	inline constexpr float DeathExitPresentationDurationSeconds = 0.50f;

	/** Brief one-or-two-jolt shake and broken-glass fade at the start of death. */
	inline constexpr float DeathShakeDurationSeconds = 0.10f;

	/** Shared all-player confirmation beat after an effect's final target is declared. */
	inline constexpr float EffectTargetConfirmationDurationSeconds = 1.5f;

	/** Shared WARD BROKEN banner and damaged player-half pulse. */
	inline constexpr float WardBreakPresentationDurationSeconds = 1.5f;

	/** Extra readable lift time before a played card begins its unchanged landing slam. */
	inline constexpr float PlayCardLiftExtensionSeconds = 0.30f;

	/** Extra presentation time spent moving slowly through a card-to-hand arc's apex. */
	inline constexpr float CardToHandApexSlowdownSeconds = 0.30f;

	/** Monotonic time-remap strength used to make card-to-hand arrivals linger near the apex. */
	inline constexpr float CardToHandApexDwellStrength = 0.85f;
}

namespace TCGPresentationMotion
{
	/** World-space height where the approach proxy hands a played card to its vertical slam. */
	inline constexpr float PlacementSlamStartHeight = 150.0f;

	/** Shared peak scale at the approach/slam handoff so the visible card never pops in size. */
	inline constexpr float PlacementSlamPeakScale = 1.35f;

	/** Small forward lean shared by the last approach frame and first slam frame. */
	inline constexpr float PlacementSlamStartFaceAngleDegrees = -3.5f;

	/** Raises every card-to-hand flight arc without changing either endpoint. */
	inline constexpr float CardToHandArcHeightMultiplier = 2.0f;

	/** Peak size reached at the apex of every card-to-hand flight. */
	inline constexpr float CardToHandPeakScale = 1.20f;

	/** Target reticle grows once, then returns to rest before disappearing. */
	inline constexpr float EffectTargetReticlePeakScale = 1.50f;

	/** ATK and DEF badges grow to this size once when their value changes. */
	inline constexpr float StatChangePulsePeakScale = 1.50f;

	/** Medium-speed clockwise turn used by the target confirmation reticle. */
	inline constexpr float EffectTargetReticleRotationDegreesPerSecond = 240.0f;
}
