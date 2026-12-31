const GLOBAL = 'global';
const TOKEN_KEY = 'swarm-bus.token';
const BUS_KEY = 'swarm-bus.bus';
const CLOSED_SHOWN = 8;
const REFRESH_DELAY = 150;
const LOAD_INTERVAL = 3000;
const MIN_SLOT_CHOICES = 16;
const UNLIMITED = 100;

const byId = (id) => document.getElementById(id);
const state = { token: '', bus: GLOBAL, overview: null, snapshot: null };

const storage = {
  read(key) {
    try { return localStorage.getItem(key) ?? ''; } catch { return ''; }
  },
  write(key, value) {
    try { localStorage.setItem(key, value); } catch { return; }
  },
};

class Unauthorized extends Error {}

function element(tag, properties = {}, ...children) {
  const node = Object.assign(document.createElement(tag), properties);
  node.append(...children.filter((child) => child !== null && child !== ''));
  return node;
}

async function command(method, params = {}) {
  const response = await fetch('/api/command', {
    method: 'POST',
    headers: { Authorization: `Bearer ${state.token}`, 'Content-Type': 'application/json' },
    body: JSON.stringify({ method, params }),
  });
  if (response.status === 401) throw new Unauthorized('Token was not accepted');
  const reply = await response.json();
  if (!reply.ok) throw new Error(reply.error);
  return reply.result;
}

function toast(text) {
  const node = byId('toast');
  node.textContent = text;
  node.hidden = false;
  clearTimeout(toast.timer);
  toast.timer = setTimeout(() => { node.hidden = true; }, 4000);
}

async function act(method, params) {
  try {
    await command(method, params);
    await refresh();
    return true;
  } catch (error) {
    toast(error.message);
    return false;
  }
}

const clockTime = (at) => new Date(at).toLocaleTimeString([], { hour: '2-digit', minute: '2-digit' });

function duration(milliseconds) {
  const seconds = Math.max(0, Math.round(milliseconds / 1000));
  if (seconds < 60) return `${seconds}s`;
  if (seconds < 3600) return `${Math.floor(seconds / 60)}m ${seconds % 60}s`;
  if (seconds < 86400) return `${Math.floor(seconds / 3600)}h ${Math.floor((seconds % 3600) / 60)}m`;
  return `${Math.floor(seconds / 86400)}d`;
}

const projectName = (id) => state.overview.projects.find((project) => project.id === id)?.name ?? id;
const inGlobal = () => state.bus === GLOBAL;
const agentName = (id) => id || 'terminal';

function renderBuses() {
  const buses = [{ id: GLOBAL, name: 'All projects' }, ...state.overview.projects.toSorted((a, b) => b.lastActiveAt - a.lastActiveAt)];
  const tally = (bus) => {
    if (bus.blockedWorks) return element('span', { className: 'tally waiting', textContent: `${bus.blockedWorks} waiting` });
    return element('span', { className: 'tally', textContent: bus.online || '' });
  };
  byId('buses').replaceChildren(...buses.map((bus) => {
    const button = element('button', { title: bus.root ?? '', onclick: () => selectBus(bus.id) },
      element('span', { className: 'name', textContent: bus.name }), tally(bus));
    button.setAttribute('aria-current', bus.id === state.bus);
    return button;
  }));
  byId('bus-select').replaceChildren(...buses.map((bus) => new Option(bus.name, bus.id, false, bus.id === state.bus)));
  const current = buses.find((bus) => bus.id === state.bus);
  byId('bus-name').textContent = current.name;
  byId('bus-root').textContent = current.root ?? 'Messages here reach agents in every project';
  byId('forget-project').hidden = inGlobal() || current.online > 0;
}

function renderMessage(message) {
  const time = element('time', { textContent: clockTime(message.at), dateTime: new Date(message.at).toISOString() });
  const place = inGlobal() && message.bus !== GLOBAL ? `${projectName(message.bus)}: ` : '';
  if (message.kind === 'event')
    return element('li', { className: 'quiet' }, `${place}${agentName(message.from)} ${message.text}`, time);
  if (message.kind === 'notice')
    return element('li', { className: 'quiet' }, `${place}Bus to ${message.to}: ${message.text}`, time);
  const sender = message.kind === 'user' ? 'You' : message.from;
  const who = message.to ? `${sender} to ${message.to === 'user' ? 'you' : message.to}` : sender;
  const thread = message.replyTo ? `, answer to #${message.replyTo}` : message.expectsReply ? `, question #${message.id}` : '';
  return element('li', { className: `said ${message.kind}` },
    element('span', { className: 'who', textContent: place + who }), element('span', { className: 'thread', textContent: thread }),
    message.urgency === 'interrupt' ? element('span', { className: 'state blocked', textContent: 'interrupt' }) : null,
    time, element('p', { textContent: message.text }));
}

function renderFeed() {
  const list = byId('messages');
  const followsEnd = list.scrollHeight - list.scrollTop - list.clientHeight < 60;
  const items = state.snapshot.messages.map(renderMessage);
  const empty = 'No messages yet. Agents appear here when they join this bus.';
  list.replaceChildren(...(items.length ? items : [element('li', { className: 'empty', textContent: empty })]));
  if (followsEnd) list.scrollTop = list.scrollHeight;

  const recipient = byId('recipient');
  const selected = recipient.value;
  const online = state.snapshot.agents.filter((agent) => agent.online);
  recipient.replaceChildren(new Option('Everyone', ''),
    ...online.map((agent) => new Option(`${agent.id}, ${presenceOf(agent)}`, agent.id)));
  recipient.value = online.some((agent) => agent.id === selected) ? selected : '';
}

function presenceOf(agent) {
  if (!agent.online) return 'left';
  if (agent.presence === 'waiting' && agent.waitingFor) return `waiting for ${agent.waitingFor}`;
  return agent.presence;
}

const action = (label, method, params, question) => element('button', {
  type: 'button',
  textContent: label,
  onclick: () => (!question || confirm(question)) && act(method, params),
});

function detail(label, values) {
  if (!values.length) return null;
  return element('p', {}, element('span', { className: 'meta', textContent: `${label} ` }),
    element('span', { className: 'path', textContent: values.join(', ') }));
}

const WORK_LABELS = { blocked: 'waiting', offered: 'open task' };
const isOpenWork = (work) => !['done', 'abandoned'].includes(work.status);

function renderWork(work) {
  const holder = work.status === 'offered' ? `offered by ${work.offeredBy || 'you'}` : work.agent;
  const team = work.team ? `, team ${work.team}` : '';
  const owner = (inGlobal() ? `${holder} in ${projectName(work.project)}` : holder) + team;
  const actions = element('div', { className: 'actions' });
  if (['blocked', 'planned'].includes(work.status)) actions.append(action('Start now', 'work.start', { work: work.id }));
  if (isOpenWork(work)) actions.append(action('Cancel', 'work.abandon', { work: work.id }, `Cancel "${work.title}" and release its files?`));
  const waiting = work.blockedBy.length ? ` for ${work.blockedBy.join(', ')}` : '';
  return element('li', { className: isOpenWork(work) ? '' : 'closed' },
    element('span', { className: 'title', textContent: work.title }), ' ',
    element('span', { className: `state ${work.status}`, textContent: (WORK_LABELS[work.status] ?? work.status) + waiting }),
    element('p', { className: 'meta', textContent: `${work.id}, ${owner}` }),
    work.details ? element('p', { textContent: work.details }) : null,
    work.goal ? element('p', {}, element('span', { className: 'meta', textContent: 'Goal ' }), work.goal) : null,
    detail('Files', work.paths), detail('Handed over', work.handedOver), detail('Provides', work.provides), detail('Needs', work.needs),
    work.result ? element('p', { textContent: work.result }) : null,
    actions.children.length ? actions : null);
}

function renderProposal(proposal) {
  const target = state.snapshot.works.find((work) => work.id === proposal.work);
  return element('li', { className: 'proposal' },
    element('span', { className: 'title', textContent: `${proposal.from} wants to share ${proposal.work}` }),
    element('p', { className: 'meta', textContent: `${target?.title ?? ''}, waiting for ${proposal.to}` }),
    element('p', { textContent: proposal.title }),
    proposal.text ? element('p', { className: 'meta', textContent: proposal.text }) : null,
    detail('Would take over', proposal.paths),
    element('div', { className: 'actions' },
      action('Accept', 'proposal.answer', { proposal: proposal.id, accept: true }),
      action('Decline', 'proposal.answer', { proposal: proposal.id, accept: false })));
}

function renderNote(note) {
  const place = inGlobal() ? ` in ${projectName(note.project)}` : '';
  return element('li', {}, element('span', { className: 'title', textContent: note.topic }),
    element('p', { textContent: note.text }), element('p', { className: 'meta', textContent: note.agent + place }),
    element('div', { className: 'actions' }, action('Delete', 'note.erase', { note: note.id }, `Delete the note "${note.topic}"?`)));
}

function jobState(job) {
  if (job.status === 'finished' && job.exitCode !== 0) return ['failed', `failed, exit ${job.exitCode}`];
  if (job.status === 'queued') return ['queued', `waiting, position ${job.position}`];
  return [job.status, job.status];
}

function jobTiming(job) {
  if (job.status === 'queued') return `waiting ${duration(Date.now() - job.createdAt)}`;
  if (!job.startedAt) return '';
  return `ran ${duration((job.finishedAt || Date.now()) - job.startedAt)}`;
}

function renderJob(job) {
  const [kind, label] = jobState(job);
  const topPriority = Math.max(0, ...state.snapshot.jobs.filter((other) => other.status === 'queued').map((other) => other.priority));
  const actions = element('div', { className: 'actions' });
  if (job.status === 'queued' && job.position > 1)
    actions.append(action('Run next', 'job.prioritize', { job: job.id, priority: topPriority + 1 }));
  if (job.status === 'queued') actions.append(action('Cancel', 'job.cancel', { job: job.id }));
  if (job.status === 'running') actions.append(action('Stop', 'job.cancel', { job: job.id }, `Stop "${job.label}"?`));
  return element('li', { className: ['queued', 'running'].includes(job.status) ? '' : 'closed' },
    element('code', { textContent: job.label }), ' ', element('span', { className: `state ${kind}`, textContent: label }),
    element('p', { className: 'meta', textContent: [job.id, agentName(job.agent), projectName(job.project), jobTiming(job)].filter(Boolean).join(', ') }),
    actions.children.length ? actions : null);
}

function renderAgent(agent) {
  const { name, provider, task, branch } = agent.profile;
  const place = inGlobal() ? projectName(agent.project) : '';
  return element('li', { className: agent.online ? '' : 'closed' },
    element('span', { className: 'title', textContent: agent.id }), ' ',
    element('span', { className: `state ${agent.online ? agent.presence : 'done'}`, textContent: presenceOf(agent) }),
    element('p', { className: 'meta', textContent: [name !== provider && name, provider, place, branch, `seen ${duration(Date.now() - agent.lastSeenAt)} ago`].filter(Boolean).join(', ') }),
    task ? element('p', { textContent: task }) : null,
    agent.online && agent.presence === 'asleep' && !agent.wakeable
      ? element('p', { className: 'meta', textContent: 'Reads messages when you continue its session' }) : null);
}

function fill(list, items, empty) {
  byId(list).replaceChildren(...(items.length ? items : [element('li', { className: 'empty', textContent: empty })]));
}

function openFirst(items, isOpen, closedAt) {
  const closed = items.filter((item) => !isOpen(item)).sort((a, b) => closedAt(b) - closedAt(a));
  return [...items.filter(isOpen), ...closed.slice(0, CLOSED_SHOWN)];
}

function renderLoad(label, load, limit) {
  const bar = element('i', { className: 'bar' }, element('b'), element('s'));
  bar.firstChild.style.width = `${Math.min(load, 100)}%`;
  bar.lastChild.style.left = `${limit}%`;
  bar.lastChild.hidden = limit === UNLIMITED;
  const text = limit === UNLIMITED ? `${load}%` : `${load}%, limit ${limit}%`;
  return element('div', { className: limit !== UNLIMITED && load > limit ? 'over' : '' },
    element('dt', { textContent: label }), element('dd', { textContent: text }), bar);
}

function renderMachine(machine) {
  const { used, queued, limits, load, overloaded } = machine;
  byId('slots').replaceChildren(
    ...Array.from({ length: limits.slots }, (_, index) => element('i', { className: index < used ? 'used' : '' })),
    element('span', { textContent: `${used} of ${limits.slots} in use` }));
  byId('load').replaceChildren(
    renderLoad('CPU', load.cpuPercent, limits.holdOnLoad ? limits.cpuPercent : UNLIMITED),
    renderLoad('Memory', load.memoryPercent, limits.holdOnLoad ? limits.memoryPercent : UNLIMITED));
  byId('hold').hidden = !(overloaded && queued && used);
  byId('hold').textContent = 'New commands wait until the load drops below the limit.';
}

async function refreshMachine() {
  if (document.hidden || !state.snapshot) return;
  state.snapshot.machine = await command('machine.get');
  renderMachine(state.snapshot.machine);
}

function renderPanels() {
  const { works, proposals, notes, jobs, agents, machine } = state.snapshot;
  const isOpenJob = (job) => ['queued', 'running'].includes(job.status);
  const order = { running: 0, queued: 1 };
  const openJobs = jobs.toSorted((a, b) => (order[a.status] ?? 2) - (order[b.status] ?? 2) || a.position - b.position);
  byId('proposals').replaceChildren(...proposals.map(renderProposal));
  fill('notes', notes.map(renderNote), 'Decisions that agents share appear here.');
  fill('works', openFirst(works, isOpenWork, (work) => work.updatedAt).map(renderWork), 'Nobody has announced work.');
  fill('jobs', openFirst(openJobs, isOpenJob, (job) => job.finishedAt).map(renderJob), 'No tests, builds or deploys are queued.');
  fill('members', openFirst(agents, (agent) => agent.online, (agent) => agent.lastSeenAt).map(renderAgent), 'No agents have joined.');
  renderMachine(machine);
  byId('count-work').textContent = works.filter(isOpenWork).length + proposals.length || '';
  byId('count-queue').textContent = jobs.filter(isOpenJob).length || '';
  byId('count-agents').textContent = agents.filter((agent) => agent.online).length || '';
}

async function refresh() {
  state.overview = await command('bus.overview');
  if (!inGlobal() && !state.overview.projects.some((project) => project.id === state.bus)) state.bus = GLOBAL;
  const bus = state.bus;
  const snapshot = await command('bus.snapshot', { bus });
  if (bus !== state.bus) return;
  state.snapshot = snapshot;
  renderBuses();
  renderFeed();
  renderPanels();
}

function scheduleRefresh() {
  if (scheduleRefresh.timer) return;
  scheduleRefresh.timer = setTimeout(() => {
    scheduleRefresh.timer = null;
    refresh().catch(showDisconnected);
  }, REFRESH_DELAY);
}

async function selectBus(id) {
  state.bus = id;
  storage.write(BUS_KEY, id);
  await refresh().catch(showDisconnected);
  byId('messages').scrollTop = byId('messages').scrollHeight;
}

function showDisconnected(error) {
  if (error instanceof Unauthorized) return showLogin();
  byId('connection').textContent = 'Disconnected, retrying';
}

function listen() {
  listen.source?.close();
  listen.source = new EventSource(`/api/events?token=${encodeURIComponent(state.token)}`);
  listen.source.onopen = () => {
    byId('connection').textContent = '';
    scheduleRefresh();
  };
  listen.source.onmessage = scheduleRefresh;
  listen.source.onerror = () => {
    showDisconnected();
    if (listen.source.readyState === EventSource.CLOSED) setTimeout(listen, 3000);
  };
}

function showLogin() {
  listen.source?.close();
  byId('app').hidden = true;
  byId('login').hidden = false;
}

function showView(view) {
  document.body.dataset.view = view;
  for (const tab of document.querySelectorAll('#views button')) tab.setAttribute('aria-selected', tab.dataset.view === view);
}

async function connect(token) {
  state.token = token;
  try {
    await refresh();
  } catch (error) {
    if (error instanceof Unauthorized) return showLogin();
    showDisconnected(error);
  }
  storage.write(TOKEN_KEY, token);
  byId('login').hidden = true;
  byId('app').hidden = false;
  byId('messages').scrollTop = byId('messages').scrollHeight;
  listen();
}

const limitInputs = () => [...byId('limits').querySelectorAll('input[type="range"]')];

function enableLoadLimits() {
  for (const id of ['limit-cpu', 'limit-memory']) byId(id).disabled = !byId('limit-hold').checked;
}

function showLimitValue(input) {
  const isPercent = input.name !== 'slots';
  const text = isPercent && Number(input.value) === UNLIMITED ? 'No limit' : `${input.value}${isPercent ? '%' : ''}`;
  byId('limits').querySelector(`output[for="${input.id}"]`).textContent = text;
}

function openLimits() {
  const { limits } = state.snapshot.machine;
  byId('limit-slots').max = Math.max(MIN_SLOT_CHOICES, limits.slots);
  for (const input of limitInputs()) {
    input.value = limits[input.name];
    showLimitValue(input);
  }
  byId('limit-hold').checked = limits.holdOnLoad;
  enableLoadLimits();
  byId('limits').returnValue = '';
  byId('limits').showModal();
}

function openTask() {
  const { projects } = state.overview;
  if (!projects.length) return toast('No projects yet. A project appears when its first agent joins.');
  byId('task').querySelector('form').reset();
  byId('task-project').replaceChildren(...projects.map((project) => new Option(project.name, project.id, false, project.id === state.bus)));
  byId('task').returnValue = '';
  byId('task').showModal();
}

byId('recipient').onchange = (event) => { byId('urgency').value = event.target.value ? 'wake' : 'normal'; };
byId('forget-project').onclick = () => {
  const question = `Remove "${projectName(state.bus)}" from the list? It returns when an agent works there again.`;
  if (confirm(question)) act('project.forget', { project: state.bus });
};
byId('open-task').onclick = openTask;
byId('cancel-task').onclick = () => byId('task').close();
byId('task').onclose = () => {
  if (byId('task').returnValue !== 'save') return;
  act('task.offer', Object.fromEntries(new FormData(byId('task').querySelector('form'))));
};
byId('open-limits').onclick = openLimits;
byId('cancel-limits').onclick = () => byId('limits').close();
for (const input of limitInputs()) input.oninput = () => showLimitValue(input);
byId('limit-hold').onchange = enableLoadLimits;
byId('limits').onclose = () => {
  if (byId('limits').returnValue !== 'save') return;
  const values = Object.fromEntries(limitInputs().map((input) => [input.name, Number(input.value)]));
  act('machine.configure', { ...values, holdOnLoad: byId('limit-hold').checked });
};
setInterval(() => refreshMachine().catch(showDisconnected), LOAD_INTERVAL);

byId('login').onsubmit = async (event) => {
  event.preventDefault();
  await connect(byId('token').value.trim());
  if (!byId('login').hidden) toast('Token was not accepted');
};

byId('composer').onsubmit = async (event) => {
  event.preventDefault();
  const text = byId('text').value.trim();
  if (!text) return;
  const sent = await act('message.send', { bus: state.bus, to: byId('recipient').value, urgency: byId('urgency').value, text });
  if (!sent) return;
  byId('text').value = '';
  byId('messages').scrollTop = byId('messages').scrollHeight;
};

byId('text').onkeydown = (event) => {
  if (event.key !== 'Enter' || event.shiftKey || event.isComposing) return;
  event.preventDefault();
  byId('composer').requestSubmit();
};

byId('only-messages').onchange = (event) => byId('messages').classList.toggle('only-messages', event.target.checked);
byId('bus-select').onchange = (event) => selectBus(event.target.value);
for (const tab of document.querySelectorAll('#views button')) tab.onclick = () => showView(tab.dataset.view);

const tokenFromLink = new URLSearchParams(location.hash.slice(1)).get('token');
if (tokenFromLink) history.replaceState(null, '', location.pathname);
state.bus = storage.read(BUS_KEY) || GLOBAL;
showView('feed');
const token = tokenFromLink || storage.read(TOKEN_KEY);
if (token) connect(token);
else showLogin();
