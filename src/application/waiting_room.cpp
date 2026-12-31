#include "application/waiting_room.hpp"

namespace swarm {

void WaitingRoom::restore(std::vector<FollowUp> followUps) {
  for (auto& followUp : followUps) followUps_.emplace(followUp.id, followUp);
}

WaitReport WaitingRoom::await(const WaitRequest& request) {
  WaitReport report{.awaited = awaitedAgent(request)};
  agents_.waitFor(request.agent, report.awaited);
  report.inbox = agents_.readInbox(request.agent);
  if (!report.inbox.messages.empty()) report.outcome = WaitOutcome::Message;
  else report.outcome = outcomeOf(request);
  if (report.outcome == WaitOutcome::Pending && isStuckWith(report.awaited, request.agent))
    report.outcome = WaitOutcome::MutualWait;
  if (report.outcome != WaitOutcome::Pending) agents_.touch(request.agent);
  return report;
}

std::string WaitingRoom::awaitedAgent(const WaitRequest& request) const {
  if (!request.peer.empty()) return agents_.get(request.peer).id;
  if (request.work.empty()) return {};
  const auto& work = works_.get(request.work);
  if (work.agent != request.agent) return work.agent;
  return work.blockedBy.empty() ? std::string() : works_.get(work.blockedBy.front()).agent;
}

WaitOutcome WaitingRoom::outcomeOf(const WaitRequest& request) const {
  if (request.question != 0) {
    if (!agents_.isOnline(request.peer)) return WaitOutcome::PeerLeft;
    const bool hasRead = agents_.get(request.peer).readUpTo >= request.question;
    return hasRead && agents_.isFree(request.peer) ? WaitOutcome::PeerFree : WaitOutcome::Pending;
  }
  if (!request.peer.empty() && agents_.isFree(request.peer)) return WaitOutcome::PeerFree;
  if (request.work.empty()) return WaitOutcome::Pending;
  const auto& work = works_.get(request.work);
  if (!work.isOpen()) return WaitOutcome::WorkFinished;
  const bool mayStart = work.agent == request.agent && work.status != WorkStatus::Blocked;
  return mayStart ? WaitOutcome::WorkMayStart : WaitOutcome::Pending;
}

bool WaitingRoom::isStuckWith(const std::string& awaited, const std::string& agent) const {
  return !awaited.empty() && agents_.isAwaiting(awaited, agent) && agents_.peekInbox(awaited).messages.empty();
}

FollowUp WaitingRoom::schedule(FollowUp followUp) {
  followUp.validate(context_.now());
  if (!followUp.work.empty()) works_.get(followUp.work);
  if (!followUp.peer.empty()) agents_.get(followUp.peer);
  followUp.project = agents_.get(followUp.agent).project;
  followUp.id = "f" + std::to_string(context_.nextSequence());
  followUps_.emplace(followUp.id, followUp);
  context_.store.save(followUp);
  return followUp;
}

void WaitingRoom::remindDue() {
  std::erase_if(followUps_, [&](const auto& entry) {
    const auto& [id, followUp] = entry;
    const auto news = newsFor(followUp);
    const bool isObsolete = !agents_.isOnline(followUp.agent);
    if (news.empty() && !isObsolete) return false;
    if (!isObsolete)
      messages_.notify(followUp.project, followUp.agent,
                       "Follow-up: " + news + (followUp.text.empty() ? "" : " Your note: " + followUp.text), Urgency::Wake);
    context_.store.removeFollowUp(id);
    return true;
  });
}

std::string WaitingRoom::newsFor(const FollowUp& followUp) const {
  if (!followUp.work.empty() && !works_.isOpen(followUp.work)) return "work " + followUp.work + " has ended.";
  if (!followUp.peer.empty() && (!agents_.knows(followUp.peer) || agents_.isFree(followUp.peer)))
    return followUp.peer + " is free now.";
  return followUp.isDue(context_.now()) ? "the time you asked for has passed." : "";
}

}
