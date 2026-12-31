#include "infrastructure/command_router.hpp"

#include <algorithm>

namespace swarm {
namespace {

constexpr Millis kPruneInterval = 10 * kMinute;
constexpr std::size_t kSnapshotMessages = 200;

template <typename T>
std::optional<T> optionalField(const Json& params, const char* name) {
  const auto found = params.find(name);
  if (found == params.end() || found->is_null()) return std::nullopt;
  return found->get<T>();
}

std::string textField(const Json& params, const char* name) { return params.value(name, std::string()); }

std::string requiredText(const Json& params, const char* name) {
  auto value = textField(params, name);
  if (value.empty()) throw DomainError(std::string("Missing parameter: ") + name);
  return value;
}

WorkDeclaration declarationFrom(const Json& params, const std::string& agent) {
  return {.agent = agent,
          .title = requiredText(params, "title"),
          .details = textField(params, "details"),
          .goal = textField(params, "goal"),
          .paths = params.value("paths", Strings{}),
          .provides = params.value("provides", Strings{}),
          .needs = params.value("needs", Strings{}),
          .planned = params.value("planned", false)};
}

WorkRevision revisionFrom(const Json& params) {
  return {.status = optionalField<WorkStatus>(params, "status"),
          .title = optionalField<std::string>(params, "title"),
          .details = optionalField<std::string>(params, "details"),
          .result = optionalField<std::string>(params, "result"),
          .goal = optionalField<std::string>(params, "goal"),
          .paths = optionalField<Strings>(params, "paths"),
          .provides = optionalField<Strings>(params, "provides"),
          .needs = optionalField<Strings>(params, "needs")};
}

}

CommandRouter::CommandRouter(BusStore& store, EventPublisher& events, const Clock& clock, LoadProbe& probe,
                             LimitsStore& limitsStore, const MachineLimits& limits, std::string token)
    : token_(std::move(token)),
      context_{store, events, clock},
      messages_(context_),
      agents_(context_, messages_),
      works_(context_, agents_, messages_),
      cooperation_(context_, agents_, works_, messages_),
      correspondence_(agents_, works_, messages_),
      waitingRoom_(context_, agents_, works_, messages_),
      notebook_(context_, messages_),
      jobs_(context_, messages_, probe, limitsStore, limits) {
  auto state = store.load();
  context_.lastSequence = state.lastSequence;
  messages_.restore(std::move(state.messages));
  agents_.restore(std::move(state.projects), std::move(state.agents));
  works_.restore(std::move(state.works));
  jobs_.restore(std::move(state.jobs));
  cooperation_.restore(std::move(state.proposals));
  notebook_.restore(std::move(state.notes));
  waitingRoom_.restore(std::move(state.followUps));
  registerProjectCommands();
  registerAgentCommands();
  registerMessageCommands();
  registerWaitingCommands();
  registerWorkCommands();
  registerCooperationCommands();
  registerJobCommands();
  registerMachineCommands();
  registerDaemonCommands();
}

bool CommandRouter::accepts(const std::string& token) const {
  if (token.size() != token_.size()) return false;
  unsigned difference = 0;
  for (std::size_t i = 0; i < token.size(); ++i) difference |= static_cast<unsigned char>(token[i] ^ token_[i]);
  return difference == 0;
}

Json CommandRouter::handle(const Json& request) {
  try {
    if (!accepts(request.value("token", ""))) throw DomainError("Invalid token");
    const auto method = request.value("method", "");
    const auto handler = handlers_.find(method);
    if (handler == handlers_.end()) throw DomainError("Unknown method: " + method);
    const auto params = request.value("params", Json::object());
    const std::lock_guard lock(mutex_);
    return {{"ok", true}, {"result", handler->second(params)}};
  } catch (const std::exception& error) {
    return {{"ok", false}, {"error", error.what()}};
  }
}

void CommandRouter::tick() {
  const std::lock_guard lock(mutex_);
  jobs_.tick();
  for (const auto& agent : agents_.retireIdle()) works_.abandonAllOf(agent.id);
  cooperation_.withdrawObsolete();
  waitingRoom_.remindDue();
  if (context_.now() - prunedAt_ < kPruneInterval) return;
  prunedAt_ = context_.now();
  messages_.prune();
  works_.prune();
  jobs_.prune();
  cooperation_.prune();
  agents_.prune();
}

void CommandRouter::registerProjectCommands() {
  handlers_["bus.overview"] = [this](const Json&) { return overview(); };
  handlers_["bus.snapshot"] = [this](const Json& params) { return snapshot(targetBus(params)); };
  handlers_["project.forget"] = [this](const Json& params) -> Json {
    agents_.forgetProject(requiredText(params, "project"));
    return true;
  };
}

void CommandRouter::registerAgentCommands() {
  handlers_["agent.join"] = [this](const Json& params) {
    const auto agent = agents_.join({.projectRoot = requiredText(params, "root"),
                                     .projectName = textField(params, "projectName"),
                                     .agentId = textField(params, "agent"),
                                     .key = textField(params, "key"),
                                     .parentKey = textField(params, "parentKey"),
                                     .profile = params.get<AgentProfile>()});
    return briefing(agent.id);
  };
  handlers_["agent.brief"] = [this](const Json& params) { return briefing(agents_.touch(requiredText(params, "agent")).id); };
  handlers_["agent.directory"] = [this](const Json&) {
    Json directory = Json::array();
    for (const auto& agent : agents_.agentsOf(kGlobalBus)) {
      if (!agent.online) continue;
      auto described = describe(agent);
      described["projectName"] = agents_.projects().at(agent.project).name;
      directory.push_back(described);
    }
    return directory;
  };
  handlers_["agent.leave"] = [this](const Json& params) -> Json {
    const auto id = requiredText(params, "agent");
    works_.abandonAllOf(id);
    return agents_.leave(id);
  };
  handlers_["agent.pause"] = [this](const Json& params) -> Json {
    const auto id = requiredText(params, "agent");
    works_.finishImplicitWork(id);
    return agents_.touch(id);
  };
  handlers_["agent.sleep"] = [this](const Json& params) -> Json {
    const auto id = requiredText(params, "agent");
    works_.finishImplicitWork(id);
    return agents_.fallAsleep(id);
  };
  handlers_["agent.standby"] = [this](const Json& params) {
    const auto standby = agents_.standBy(requiredText(params, "key"));
    auto described = describe(standby.inbox);
    described.update({{"agent", standby.agent}, {"asleep", standby.asleep}, {"since", standby.since}});
    return described;
  };
  handlers_["agent.prompted"] = [this](const Json& params) -> Json {
    agents_.hearFromUser(requiredText(params, "agent"));
    return true;
  };
}

void CommandRouter::registerMessageCommands() {
  handlers_["message.send"] = [this](const Json& params) -> Json {
    const auto sender = textField(params, "agent");
    if (!sender.empty()) agents_.touch(sender);
    const auto receipt = correspondence_.send({.agent = sender,
                                               .bus = targetBus(params),
                                               .to = textField(params, "to"),
                                               .text = requiredText(params, "text"),
                                               .replyTo = params.value("replyTo", Sequence{0}),
                                               .expectsReply = params.value("expectsReply", false),
                                               .urgency = optionalField<Urgency>(params, "urgency")});
    Json described = receipt.message;
    described["recipients"] = receipt.recipients;
    return described;
  };
  handlers_["message.inbox"] = [this](const Json& params) {
    const auto id = requiredText(params, "agent");
    agents_.touch(id);
    return describe(params.value("peek", false) ? agents_.peekInbox(id) : agents_.readInbox(id));
  };
}

void CommandRouter::registerWaitingCommands() {
  handlers_["agent.await"] = [this](const Json& params) {
    const auto report = waitingRoom_.await({.agent = requiredText(params, "agent"),
                                            .work = textField(params, "work"),
                                            .peer = textField(params, "peer"),
                                            .question = params.value("question", Sequence{0})});
    auto described = describe(report.inbox);
    described.update({{"outcome", report.outcome}, {"awaited", report.awaited}});
    return described;
  };
  handlers_["followup.schedule"] = [this](const Json& params) -> Json {
    const auto minutes = params.value("minutes", 0);
    return waitingRoom_.schedule({.agent = agents_.touch(requiredText(params, "agent")).id,
                                  .work = textField(params, "work"),
                                  .peer = textField(params, "peer"),
                                  .text = textField(params, "text"),
                                  .dueAt = minutes == 0 ? 0 : context_.now() + minutes * kMinute});
  };
}

void CommandRouter::registerWorkCommands() {
  handlers_["work.announce"] = [this](const Json& params) {
    const auto agent = agents_.touch(requiredText(params, "agent"));
    return describe(works_.announce(declarationFrom(params, agent.id)));
  };
  handlers_["work.update"] = [this](const Json& params) {
    const auto agent = agents_.touch(requiredText(params, "agent"));
    auto described = describe(works_.update(agent.id, requiredText(params, "work"), revisionFrom(params)));
    if (works_.openWorksOf(agent.id).empty()) described["openTasks"] = works_.openTasksOf(agent.project);
    return described;
  };
  handlers_["work.get"] = [this](const Json& params) -> Json { return works_.get(requiredText(params, "work")); };
  handlers_["work.claim"] = [this](const Json& params) -> Json {
    const auto agent = agents_.touch(requiredText(params, "agent"));
    const auto obstacle = works_.claimForEdit(agent.id, requiredText(params, "path"));
    if (!obstacle) return {{"allowed", true}};
    return {{"allowed", false}, {"holder", *obstacle}, {"holderName", agents_.displayName(obstacle->agent)}};
  };
  handlers_["work.start"] = [this](const Json& params) -> Json {
    works_.startByUser(requiredText(params, "work"));
    return works_.get(requiredText(params, "work"));
  };
  handlers_["work.abandon"] = [this](const Json& params) -> Json {
    works_.abandonByUser(requiredText(params, "work"));
    return works_.get(requiredText(params, "work"));
  };
}

void CommandRouter::registerCooperationCommands() {
  handlers_["task.offer"] = [this](const Json& params) -> Json {
    const auto author = textField(params, "agent");
    if (!author.empty()) agents_.touch(author);
    if (const auto work = textField(params, "work"); !work.empty())
      return works_.handOff(author, work, textField(params, "details"), textField(params, "to"));
    const auto project = targetBus(params);
    if (project == kGlobalBus) throw DomainError("Choose a project for the task");
    return works_.offerNew(project, declarationFrom(params, author));
  };
  handlers_["task.take"] = [this](const Json& params) {
    const auto agent = agents_.touch(requiredText(params, "agent"));
    return describe(works_.take(agent.id, requiredText(params, "work")));
  };
  handlers_["proposal.send"] = [this](const Json& params) -> Json {
    const auto agent = agents_.touch(requiredText(params, "agent"));
    return cooperation_.propose({.agent = agent.id,
                                 .work = requiredText(params, "work"),
                                 .partnerWork = textField(params, "myWork"),
                                 .title = requiredText(params, "title"),
                                 .text = textField(params, "text"),
                                 .paths = params.value("paths", Strings{})});
  };
  handlers_["proposal.answer"] = [this](const Json& params) -> Json {
    const auto agent = textField(params, "agent");
    if (!agent.empty()) agents_.touch(agent);
    return cooperation_.answer({.agent = agent,
                                .proposal = requiredText(params, "proposal"),
                                .accepted = params.at("accept").get<bool>(),
                                .text = textField(params, "text"),
                                .paths = params.value("paths", Strings{})});
  };
  handlers_["note.write"] = [this](const Json& params) -> Json {
    const auto agent = agents_.touch(requiredText(params, "agent"));
    return notebook_.write(agent.project, agent.id, requiredText(params, "topic"), requiredText(params, "text"));
  };
  handlers_["note.erase"] = [this](const Json& params) -> Json {
    notebook_.erase(requiredText(params, "note"));
    return true;
  };
}

void CommandRouter::registerJobCommands() {
  handlers_["job.request"] = [this](const Json& params) {
    const auto agent = textField(params, "agent");
    return describe(jobs_.request({.project = projectOfJob(params),
                                   .agent = agents_.knows(agent) ? agent : std::string(),
                                   .kind = params.value("kind", JobKind::Other),
                                   .label = requiredText(params, "label"),
                                   .exclusiveKey = textField(params, "exclusiveKey"),
                                   .weight = params.value("weight", 1)}));
  };
  handlers_["job.heartbeat"] = [this](const Json& params) {
    const auto job = jobs_.heartbeat(requiredText(params, "job"));
    if (agents_.knows(job.agent)) agents_.keepAlive(job.agent);
    return describe(job);
  };
  handlers_["job.finish"] = [this](const Json& params) {
    return describe(jobs_.finish(requiredText(params, "job"), params.value("exitCode", 0)));
  };
  handlers_["job.cancel"] = [this](const Json& params) { return describe(jobs_.cancel(requiredText(params, "job"))); };
  handlers_["job.prioritize"] = [this](const Json& params) {
    return describe(jobs_.prioritize(requiredText(params, "job"), params.at("priority").get<int>()));
  };
}

void CommandRouter::registerMachineCommands() {
  handlers_["machine.get"] = [this](const Json&) { return machine(); };
  handlers_["machine.configure"] = [this](const Json& params) {
    Json limits = jobs_.limits();
    limits.update(params);
    jobs_.changeLimits(limits.get<MachineLimits>());
    return machine();
  };
}

void CommandRouter::registerDaemonCommands() {
  handlers_["daemon.ping"] = [](const Json&) -> Json { return {{"version", SWARM_BUS_VERSION}}; };
  handlers_["daemon.stop"] = [this](const Json&) -> Json {
    stopRequested_ = true;
    return true;
  };
}

std::string CommandRouter::targetBus(const Json& params) {
  const auto bus = textField(params, "bus");
  if (bus == kGlobalBus) return bus;
  if (!bus.empty()) {
    if (!agents_.projects().contains(bus)) throw DomainError("Unknown bus: " + bus);
    return bus;
  }
  if (const auto agent = textField(params, "agent"); !agent.empty()) return agents_.get(agent).project;
  if (const auto root = textField(params, "root"); !root.empty())
    return agents_.openProject(root, textField(params, "projectName")).id;
  return kGlobalBus;
}

std::string CommandRouter::projectOfJob(const Json& params) const {
  const auto agent = textField(params, "agent");
  return agents_.knows(agent) ? agents_.get(agent).project : agents_.projectAt(textField(params, "root"));
}

Json CommandRouter::describe(const BoardChange& change) const {
  Json relations = Json::array();
  for (const auto& relation : change.relations) {
    Json described = relation;
    described["agentName"] = agents_.displayName(relation.agent);
    relations.push_back(described);
  }
  return {{"work", change.work}, {"relations", relations}};
}

Json CommandRouter::describe(const Message& message) const {
  Json described = message;
  described["fromName"] = message.from.empty() ? "" : agents_.displayName(message.from);
  return described;
}

Json CommandRouter::describe(const Job& job) const {
  Json described = job;
  described["position"] = jobs_.queue().positionOf(job.id);
  return described;
}

Json CommandRouter::describe(const AgentState& agent) const {
  Json described = agent;
  described["wakeable"] = agents_.isListening(agent.id);
  return described;
}

Json CommandRouter::describe(const Inbox& inbox) const {
  Json messages = Json::array();
  for (const auto& message : inbox.messages) messages.push_back(describe(message));
  return {{"messages", messages}, {"hasUserMessage", inbox.hasUserMessage()}};
}

Json CommandRouter::machine() const {
  const auto& queue = jobs_.queue();
  return {{"used", queue.usedSlots()},
          {"queued", queue.queued().size()},
          {"limits", jobs_.limits()},
          {"load", jobs_.load()},
          {"overloaded", !jobs_.limits().allows(jobs_.load())}};
}

Json CommandRouter::overview() const {
  Json projects = Json::array();
  for (const auto& [id, project] : agents_.projects()) {
    Json described = project;
    const auto members = agents_.agentsOf(id);
    const auto works = works_.worksOf(id);
    described["online"] = std::count_if(members.begin(), members.end(), [](const auto& agent) { return agent.online; });
    described["openWorks"] = std::count_if(works.begin(), works.end(), [](const auto& work) { return work.isOpen(); });
    described["blockedWorks"] = std::count_if(works.begin(), works.end(),
                                              [](const auto& work) { return work.status == WorkStatus::Blocked; });
    projects.push_back(described);
  }
  return {{"projects", projects}, {"machine", machine()}, {"version", SWARM_BUS_VERSION}};
}

Json CommandRouter::snapshot(const std::string& bus) const {
  Json jobs = Json::array();
  for (const auto& job : jobs_.queue().queued()) jobs.push_back(describe(job));
  for (const auto& [id, job] : jobs_.queue().all()) {
    const bool inScope = bus == kGlobalBus || job.project == bus;
    if (job.status == JobStatus::Running || (!job.isOpen() && inScope)) jobs.push_back(describe(job));
  }
  Json messages = Json::array();
  for (const auto& message : messages_.historyOf(bus, kSnapshotMessages)) messages.push_back(describe(message));
  Json agents = Json::array();
  for (const auto& agent : agents_.agentsOf(bus)) agents.push_back(describe(agent));
  return {{"bus", bus},
          {"agents", agents},
          {"works", works_.worksOf(bus)},
          {"proposals", cooperation_.pendingIn(bus)},
          {"notes", notebook_.notesOf(bus)},
          {"jobs", jobs},
          {"messages", messages},
          {"machine", machine()}};
}

Json CommandRouter::briefing(const std::string& agentId) const {
  const auto& agent = agents_.get(agentId);
  Json peers = Json::array();
  for (const auto& peer : agents_.agentsOf(agent.project))
    if (peer.online && peer.id != agentId) peers.push_back(describe(peer));
  Json works = Json::array();
  for (const auto& work : works_.worksOf(agent.project))
    if (work.isOpen()) works.push_back(work);
  Json guidance = Json::array();
  for (const auto& message : messages_.recentUserGuidance(agent.project)) guidance.push_back(describe(message));
  Json proposals = Json::array();
  for (const auto& proposal : cooperation_.pendingIn(agent.project))
    if (proposal.to == agentId) proposals.push_back(proposal);
  return {{"agent", agent},
          {"project", agents_.projects().at(agent.project)},
          {"peers", peers},
          {"works", works},
          {"proposals", proposals},
          {"notes", notebook_.notesOf(agent.project)},
          {"guidance", guidance},
          {"machine", machine()}};
}

}
