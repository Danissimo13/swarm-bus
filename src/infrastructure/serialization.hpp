#pragma once

#include <nlohmann/json.hpp>

#include "application/ports.hpp"

namespace swarm {

using Json = nlohmann::json;

inline std::string toText(const Json& json, int indent = -1) {
  return json.dump(indent, ' ', false, Json::error_handler_t::replace);
}

NLOHMANN_JSON_SERIALIZE_ENUM(MessageKind, {{MessageKind::Event, "event"},
                                           {MessageKind::User, "user"},
                                           {MessageKind::Agent, "agent"},
                                           {MessageKind::Notice, "notice"}})
NLOHMANN_JSON_SERIALIZE_ENUM(WorkStatus, {{WorkStatus::Active, "active"},
                                          {WorkStatus::Planned, "planned"},
                                          {WorkStatus::Blocked, "blocked"},
                                          {WorkStatus::Offered, "offered"},
                                          {WorkStatus::Done, "done"},
                                          {WorkStatus::Abandoned, "abandoned"}})
NLOHMANN_JSON_SERIALIZE_ENUM(RelationKind, {{RelationKind::Similar, "similar"},
                                            {RelationKind::PathOverlap, "path_overlap"},
                                            {RelationKind::Duplicate, "duplicate"},
                                            {RelationKind::Dependency, "dependency"},
                                            {RelationKind::Reusable, "reusable"},
                                            {RelationKind::SharedGoal, "shared_goal"},
                                            {RelationKind::OpenTask, "open_task"}})
NLOHMANN_JSON_SERIALIZE_ENUM(ProposalStatus, {{ProposalStatus::Pending, "pending"},
                                              {ProposalStatus::Accepted, "accepted"},
                                              {ProposalStatus::Declined, "declined"},
                                              {ProposalStatus::Withdrawn, "withdrawn"}})
NLOHMANN_JSON_SERIALIZE_ENUM(JobKind, {{JobKind::Other, "other"},
                                       {JobKind::Test, "test"},
                                       {JobKind::Build, "build"},
                                       {JobKind::Deploy, "deploy"}})
NLOHMANN_JSON_SERIALIZE_ENUM(JobStatus, {{JobStatus::Queued, "queued"},
                                         {JobStatus::Running, "running"},
                                         {JobStatus::Finished, "finished"},
                                         {JobStatus::Cancelled, "cancelled"},
                                         {JobStatus::Expired, "expired"}})

NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(MachineLoad, cpuPercent, memoryPercent)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(MachineLimits, slots, holdOnLoad, cpuPercent, memoryPercent)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(Project, id, name, root, lastActiveAt)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(AgentProfile, name, provider, task, worktree, branch)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(AgentState, id, project, key, profile, online, joinedAt, lastSeenAt,
                                                readUpTo)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(Message, id, bus, kind, from, to, audience, text, replyTo, at)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(Work, id, project, agent, offeredBy, title, details, goal, team,
                                                paths, handedOver, provides, needs, blockedBy, result, status, implicit,
                                                createdAt, updatedAt)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(Proposal, id, project, work, from, to, partnerWork, title, text, paths,
                                                status, at)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(Note, id, project, topic, text, agent, at)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(Relation, kind, work, agent, title, subject, result, blocking)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(Job, id, project, agent, kind, label, exclusiveKey, weight, priority,
                                                status, exitCode, leaseLength, heartbeatAt, createdAt, startedAt,
                                                finishedAt)

}
