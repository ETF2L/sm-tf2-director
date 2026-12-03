// Copyright 2026 ETF2L Contributors, Dave

#include "live_director.h"

#include <algorithm>
#include <utility>

namespace tf2director {

void LiveDirector::Reset(const std::string &mapName, float tickInterval)
{
	map_ = director::MapInfo{};
	map_.name = mapName;
	director_ = std::make_unique<director::Director>(map_, director::Settings{});
	director_->SetTickInterval(tickInterval);
	waiting_ = WaitingShot{};
	subjects_ = director::RigSubjects{};
	poses_ = std::array<RigPose, director::kRigCount>{};
	planned_ = PlannedShot{};
	lastPair_ = std::array<int, director::kPlannedRigTypes>{};
	stepMilliseconds_ = 0.0;
	stepTimes_.clear();
}

director::Director &LiveDirector::Get()
{
	return const_cast<director::Director &>(std::as_const(*this).Get());
}

const director::Director &LiveDirector::Get() const
{
	if (!director_)
		throw UsageError("no director yet: call TF2Director_Reset at the map's start");
	return *director_;
}

void LiveDirector::AddCamera(const director::MapCamera &camera)
{
	Get();
	map_.cameras.push_back(camera);
	ApplyMap();
}

void LiveDirector::ClearControlPoints()
{
	Get();
	map_.points.clear();
	ApplyMap();
}

int LiveDirector::AddControlPoint(director::Vec3 position)
{
	Get();
	int index = static_cast<int>(map_.points.size());
	if (index >= director::kMaxControlPoints)
		throw UsageError("a map has at most " + std::to_string(director::kMaxControlPoints) + " control points");

	director::ControlPoint point;
	point.index = index;
	point.position = position;
	map_.points.push_back(point);
	ApplyMap();
	return index;
}

void LiveDirector::ApplyMap()
{
	director_->SetMap(map_);
}

director::ShotDecision LiveDirector::Decide(int broadcastTick, const director::World &world)
{
	auto start = std::chrono::steady_clock::now();
	stepMilliseconds_ = 0.0;
	director::ShotDecision decided = Get().Decide(broadcastTick, world);
	CountStepTime(start);
	waiting_ = WaitingShot{};
	if (decided.decision == director::Decision::Keep)
		return decided;

	waiting_.waiting = true;
	waiting_.decided = decided;
	waiting_.broadcastTick = broadcastTick;
	return decided;
}

void LiveDirector::StartShot(int serverTick)
{
	director::Director &director = Get();
	if (!waiting_.waiting)
		throw UsageError("no decided shot waits: TF2Director_StartShot follows a TF2Director_Decide that cut or extended");

	auto start = std::chrono::steady_clock::now();
	const director::CurrentShot before = director.Current();
	director.SetServerTick(serverTick);
	const director::ShotDecision &decided = waiting_.decided;
	director.StartShot(decided.shot, decided.candidate, waiting_.broadcastTick,
	                   decided.decision == director::Decision::Extend);

	const director::CurrentShot &after = director.Current();
	bool isPlanned = after.plannedRig != director::kNoRig;
	bool isSameScene = isPlanned && before.plannedRig == after.plannedRig && before.scene.SameAs(after.scene);
	if (!isPlanned) {
		planned_ = PlannedShot{};
	} else if (!isSameScene) {
		size_t type = static_cast<size_t>(director::PlannedRigTypeOf(after.plannedRig));
		lastPair_[type] = 1 - lastPair_[type];
		planned_ = PlannedShot{after.plannedRig, lastPair_[type], waiting_.broadcastTick};
	}
	waiting_ = WaitingShot{};
	CountStepTime(start);
}

void LiveDirector::ForgetCurrentShot()
{
	Get().ForgetCurrentShot();
	waiting_ = WaitingShot{};
	planned_ = PlannedShot{};
}

void LiveDirector::FinishStep(int broadcastTick, const director::World &world)
{
	auto start = std::chrono::steady_clock::now();
	Get().FinishStep(broadcastTick, world);
	CountStepTime(start);
	stepTimes_.push_back(static_cast<float>(stepMilliseconds_));
	stepMilliseconds_ = 0.0;
}

bool LiveDirector::GetPlannedShot(PlannedShot &shot) const
{
	Get();
	if (planned_.rig == director::kNoRig)
		return false;
	shot = planned_;
	return true;
}

bool LiveDirector::PlannedPoseAt(int tick, director::Vec3 &origin, director::Vec3 &look) const
{
	const director::Director &director = Get();
	if (planned_.rig == director::kNoRig)
		return false;
	return director.GetPlannedRigs().FramePoseAt(tick, origin, look);
}

StepTimes LiveDirector::GetStepTimes() const
{
	Get();
	StepTimes times;
	if (stepTimes_.empty())
		return times;
	std::vector<float> sorted = stepTimes_;
	std::sort(sorted.begin(), sorted.end());
	size_t last = sorted.size() - 1;
	times.steps = static_cast<int>(sorted.size());
	times.median = sorted[last / 2];
	times.p99 = sorted[last * 99 / 100];
	times.max = sorted[last];
	return times;
}

bool LiveDirector::CloseLog()
{
	director::TimelineLogWriter &log = Get().Log();
	log.Close();
	return !log.Failed();
}

void LiveDirector::CountStepTime(std::chrono::steady_clock::time_point start)
{
	stepMilliseconds_ += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}

void LiveDirector::SetRigSubject(int client, const director::RigSubject &subject)
{
	Get();
	if (client < 1 || client > director::kMaxPlayers)
		throw UsageError("client " + std::to_string(client) + " is out of range");
	subjects_[static_cast<size_t>(client)] = subject;
}

bool LiveDirector::StepRigs(int tick, float dt, const director::World &world)
{
	director::Director &director = Get();
	director.StepRigsLive(tick, dt, subjects_, world);
	subjects_ = director::RigSubjects{};

	for (int rig = 0; rig < director::kRigCount; rig++) {
		const director::RigState &state = director.GetRigs().State(rig);
		RigPose &pose = poses_[static_cast<size_t>(rig)];
		pose.running = state.running;
		pose.origin = state.origin;
		pose.look = state.look;
		pose.jumped = state.jumped;
	}

	if (!director.SampleRigs(tick))
		return false;
	director.Log().WriteRigs(director.GetRigs(), tick);
	return true;
}

const RigPose &LiveDirector::PoseOf(int rig) const
{
	Get();
	if (rig < 0 || rig >= director::kRigCount)
		throw UsageError("rig " + std::to_string(rig) + " is out of range");
	return poses_[static_cast<size_t>(rig)];
}

} // namespace tf2director
