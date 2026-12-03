// Copyright 2026 ETF2L Contributors, Dave
#include "director/policy_scoring.h"

namespace director {

float PlayerFutureScore(const Timeline &timeline, const Snapshots &snapshots, int client, int broadcastTick,
                        int windowTicks) {
	int endTick = broadcastTick + windowTicks;

	float score = 0.0f;
	for (int index = timeline.FirstIndexAtOrAfter(broadcastTick); index < timeline.Length(); index++) {
		const Fact &fact = timeline.Get(index);
		if (fact.tick > endTick) {
			break;
		}

		score += FactScoreForPlayer(fact, client) * TimeWeight(fact.tick - broadcastTick, windowTicks);
	}

	return score + SituationScore(snapshots, client, broadcastTick);
}

float FactScoreForPlayer(const Fact &fact, int client) {
	switch (fact.kind) {
		case FactKind::Damage:
			return fact.actor == client ? static_cast<float>(fact.amount) * kScoreDamagePerPoint : 0.0f;
		case FactKind::Kill:
			if (fact.actor == client) {
				return kScoreKill;
			}
			if (fact.affected == client) {
				return kScoreDeath;
			}
			if (fact.amount == client) {
				return kScoreAssist;
			}
			break;
		case FactKind::UberDeploy:
			if (fact.affected == client) {
				return kScoreUberReceived;
			}
			if (fact.actor == client) {
				return kScoreUberGiven;
			}
			break;
		case FactKind::MedicDeath:
			return fact.affected == client ? kScoreMedicDying : 0.0f;
		case FactKind::CapBlocked:
			return fact.actor == client ? kScoreCapBlock : 0.0f;
		case FactKind::Jump:
			return fact.actor == client ? kScoreJump : 0.0f;
		default:
			break;
	}

	return 0.0f;
}

float SituationScore(const Snapshots &snapshots, int client, int broadcastTick) {
	PlayerSample sample;
	if (!snapshots.GetAt(client, broadcastTick, sample) || !sample.alive) {
		return 0.0f;
	}

	float score = 0.0f;
	if (sample.playerClass == kClassMedic && sample.uberCharge >= kUberReadyCharge) {
		score += kScoreUberReady;
	}
	if (sample.healers > 0) {
		score += kScoreBeingHealed;
	}
	if (sample.playerClass == kClassSpy) {
		score += kScoreSpyDowntime;
	}
	if (sample.playerClass == kClassSniper) {
		score += kScoreSniperDowntime;
	}
	return score;
}

float TimeWeight(int ticksAhead, int windowTicks) {
	if (windowTicks <= 0 || ticksAhead <= 0) {
		return 1.0f;
	}

	return 1.0f - (1.0f - kScoreFarWeight) * static_cast<float>(ticksAhead) / static_cast<float>(windowTicks);
}

}  // namespace director
