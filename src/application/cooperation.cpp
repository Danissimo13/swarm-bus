#include "application/cooperation.hpp"

#include <algorithm>

namespace swarm {
namespace {

std::string joined(const Strings& items) {
  std::string text;
  for (const auto& item : items) text += (text.empty() ? "" : ", ") + item;
  return text;
}

std::string sentence(const std::string& text) { return text.empty() ? "" : " " + text; }

}

void Cooperation::restore(std::vector<Proposal> proposals) {
  for (auto& proposal : proposals) proposals_.emplace(proposal.id, proposal);
}

Proposal Cooperation::propose(const ProposalRequest& request) {
  const auto target = works_.get(request.work);
  const auto& agent = agents_.get(request.agent);
  if (target.project != agent.project) throw DomainError("Work " + target.id + " belongs to another project");
  if (target.status == WorkStatus::Offered) throw DomainError("Nobody owns " + target.id + ". Take it with bus_take");
  if (!target.isOpen()) throw DomainError("Work is already closed: " + target.id);
  if (target.agent == agent.id) throw DomainError("Work " + target.id + " is yours. Offer parts of it with bus_offer");
  for (const auto& pending : pendingIn(agent.project))
    if (pending.from == agent.id && pending.work == target.id)
      throw DomainError("Your proposal " + pending.id + " still waits for an answer");
  if (!request.partnerWork.empty() && works_.get(request.partnerWork).agent != agent.id)
    throw DomainError("Work " + request.partnerWork + " is not yours");

  Proposal proposal{.id = "p" + std::to_string(context_.nextSequence()),
                    .project = agent.project,
                    .work = target.id,
                    .from = agent.id,
                    .to = target.agent,
                    .partnerWork = request.partnerWork.empty() ? workWaitingFor(agent.id, target.id) : request.partnerWork,
                    .title = request.title,
                    .text = request.text,
                    .paths = request.paths,
                    .at = context_.now()};
  proposals_.emplace(proposal.id, proposal);
  persist(proposal);
  const auto wanted = proposal.paths.empty() ? "" : " They want to take over: " + joined(proposal.paths) + ".";
  messages_.notify(proposal.project, proposal.to,
                   agents_.displayName(proposal.from) + " proposes to cooperate on your " + target.id + " \"" +
                       target.title + "\": " + proposal.title + "." + sentence(proposal.text) + wanted + " Answer " + proposal.id + " with bus_answer.",
                   Urgency::Wake);
  return proposal;
}

Proposal Cooperation::answer(const ProposalAnswer& answer) {
  auto& proposal = mutableProposal(answer.proposal);
  const bool byUser = answer.agent.empty();
  if (!byUser && proposal.to != answer.agent) throw DomainError("Proposal " + proposal.id + " is not addressed to you");
  if (isObsolete(proposal)) throw DomainError("Proposal " + proposal.id + " is no longer relevant");
  proposal.settle(answer.accepted ? ProposalStatus::Accepted : ProposalStatus::Declined);
  persist(proposal);
  const auto author = byUser ? std::string("The user") : agents_.displayName(answer.agent);
  if (!answer.accepted) {
    messages_.notify(proposal.project, proposal.from, author + " declined " + proposal.id + "." + sentence(answer.text), Urgency::Wake);
    return proposal;
  }

  const auto paths = answer.paths.empty() ? proposal.paths : answer.paths;
  const auto partnerWork = works_.share(
      {.work = proposal.work, .partner = proposal.from, .partnerWork = proposal.partnerWork, .title = proposal.title, .paths = paths});
  proposal.partnerWork = partnerWork.id;
  persist(proposal);
  const auto agreement = "You are now team " + partnerWork.team + " for \"" + partnerWork.goal + "\". " +
                         (paths.empty() ? std::string() : "Handed over: " + joined(paths) + ". ");
  messages_.notify(proposal.project, proposal.from,
                   author + " accepted " + proposal.id + "." + sentence(answer.text) + " " + agreement + "Your part is " +
                       partnerWork.id + (partnerWork.status == WorkStatus::Blocked ? ", still waiting." : ", you may start."),
                   Urgency::Wake);
  if (byUser)
    messages_.notify(proposal.project, proposal.to,
                     "The user accepted " + proposal.id + " from " + agents_.displayName(proposal.from) + ". " + agreement +
                         "Do not edit what was handed over.",
                     Urgency::Wake);
  return proposal;
}

std::vector<Proposal> Cooperation::pendingIn(const std::string& project) const {
  std::vector<Proposal> pending;
  for (const auto& [id, proposal] : proposals_)
    if (proposal.isPending() && (project == kGlobalBus || proposal.project == project)) pending.push_back(proposal);
  return pending;
}

void Cooperation::withdrawObsolete() {
  for (auto& [id, proposal] : proposals_) {
    if (!proposal.isPending() || !isObsolete(proposal)) continue;
    proposal.settle(ProposalStatus::Withdrawn);
    persist(proposal);
    if (agents_.isOnline(proposal.from))
      messages_.notify(proposal.project, proposal.from, "Proposal " + id + " is closed: " + proposal.work + " has ended.");
  }
}

void Cooperation::prune() {
  std::erase_if(proposals_, [&](const auto& entry) {
    const bool obsolete = !entry.second.isPending() && context_.now() - entry.second.at > kKeepSettledFor;
    if (obsolete) context_.store.removeProposal(entry.first);
    return obsolete;
  });
}

Proposal& Cooperation::mutableProposal(const std::string& id) {
  const auto found = proposals_.find(id);
  if (found == proposals_.end()) throw DomainError("Unknown proposal: " + id);
  return found->second;
}

std::string Cooperation::workWaitingFor(const std::string& agent, const std::string& target) const {
  for (const auto& work : works_.openWorksOf(agent))
    if (std::count(work.blockedBy.begin(), work.blockedBy.end(), target) > 0) return work.id;
  return {};
}

bool Cooperation::isObsolete(const Proposal& proposal) const {
  return !agents_.isOnline(proposal.from) || !works_.isOwnedBy(proposal.work, proposal.to);
}

void Cooperation::persist(const Proposal& proposal) {
  context_.store.save(proposal);
  context_.events.changed(proposal.project, "proposal");
}

}
