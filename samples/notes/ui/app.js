'use strict';

const n = yurba.native;
const $ = (id) => document.getElementById(id);
const DIR = 'notes';

let notes = [];          // {name, title, mtime}
let current = null;      // file name
let dirty = false;
let saveTimer = 0;
let dataDir = '';

const titleOf = (text) => (text.split('\n').find((l) => l.trim()) || 'Untitled').replace(/^#+\s*/, '').trim();
const fmtDate = (ms) => new Date(ms).toLocaleString('en-US', { day: 'numeric', month: 'short', hour: '2-digit', minute: '2-digit' });

async function load() {
  await n.fs.mkdir(DIR);
  const files = (await n.fs.list(DIR)).filter((e) => e.file && e.name.endsWith('.md'));

  notes = await Promise.all(files.map(async (f) => ({
    name: f.name,
    mtime: f.mtime,
    title: titleOf(await n.fs.readText(`${DIR}/${f.name}`)),
  })));

  notes.sort((a, b) => b.mtime - a.mtime);
  render();
}

function render() {
  const q = $('search').value.trim().toLowerCase();
  const list = $('list');

  list.textContent = '';
  for (const note of notes) {
    if (q && !note.title.toLowerCase().includes(q)) continue;

    const li = document.createElement('li');
    li.className = note.name === current ? 'active' : '';

    const t = document.createElement('div');
    t.className = 'title';
    t.textContent = note.title;

    const d = document.createElement('div');
    d.className = 'date';
    d.textContent = fmtDate(note.mtime);

    li.append(t, d);
    li.addEventListener('click', () => open(note.name));
    list.appendChild(li);
  }
}

async function open(name) {
  await save();
  current = name;

  $('text').value = await n.fs.readText(`${DIR}/${name}`);
  $('name').textContent = titleOf($('text').value);

  n.store.set('last', name);

  render();
  stats();

  $('text').focus();
}

async function save() {
  clearTimeout(saveTimer);
  if (!dirty || !current) return;

  dirty = false;

  const text = $('text').value;
  await n.fs.writeText(`${DIR}/${current}`, text);

  const note = notes.find((x) => x.name === current);
  if (note) {
    note.title = titleOf(text);
    note.mtime = Date.now();
  }

  $('name').textContent = titleOf(text);
  $('saved').textContent = 'Saved';

  render();
}

async function create(text = '# New note\n\n') {
  await save();

  const name = `note-${Date.now()}.md`;
  await n.fs.writeText(`${DIR}/${name}`, text);

  notes.unshift({ name, title: titleOf(text), mtime: Date.now() });

  await open(name);
}

async function stats() {
  const s = await n.notes.stats($('text').value);

  $('stats').textContent = `${s.words} words · ${s.lines} lines · ${s.chars} characters`;
}

$('text').addEventListener('input', () => {
  dirty = true;
  $('saved').textContent = '';

  clearTimeout(saveTimer);
  saveTimer = setTimeout(save, 700);

  stats();
});

$('search').addEventListener('input', render);
$('new').addEventListener('click', () => create());

$('import').addEventListener('click', async () => {
  const path = await n.dialog.open({ title: 'Import a note', filters: [{ name: 'Text', extensions: ['md', 'txt'] }] });
  if (path) await create(await n.fs.readText(path));
});

$('export').addEventListener('click', async () => {
  if (!current) return;

  await save();

  const path = await n.dialog.save({
    title: 'Export the note',
    defaultPath: `${titleOf($('text').value)}.md`,
    filters: [{ name: 'Markdown', extensions: ['md'] }, { name: 'Text', extensions: ['txt'] }],
  });

  if (!path) return;

  await n.fs.writeText(path, $('text').value);
  n.notification.show({ title: 'Note saved', body: path });
});

yurba.on('window:files-dropped', async ({ paths }) => {
  for (const p of paths)
    if (/\.(md|txt)$/i.test(p)) await create(await n.fs.readText(p));
});

$('folder').addEventListener('click', async () => {
  if (current) n.shell.showInFolder(`${dataDir}\\${DIR}\\${current}`);
});

$('delete').addEventListener('click', async () => {
  if (!current) return;

  if (!(await n.dialog.confirm('Delete this note? It goes to the Recycle Bin.', 'Notes'))) return;

  dirty = false;
  await n.fs.remove(`${DIR}/${current}`, { trash: true });

  notes = notes.filter((x) => x.name !== current);
  current = null;

  $('text').value = '';
  $('name').textContent = '—';

  render();
  if (notes.length) open(notes[0].name);
});

$('min').addEventListener('click', () => n.window.minimize());
$('max').addEventListener('click', () => n.window.toggleMaximize());
$('close').addEventListener('click', () => n.window.close());

yurba.on('window:state', (s) => { $('max').innerHTML = s.maximized ? '&#xE923;' : '&#xE922;'; });

// saves unsaved text before the window closes
n.window.preventClose(true);

yurba.on('window:close-requested', async () => {
  await save();
  n.window.close();
});

n.tray.set({
  tooltip: 'Notes',
  menu: [{ id: 'show', label: 'Show' }, { id: 'new', label: 'New note' }, '-', { id: 'quit', label: 'Quit' }],
});

yurba.on('tray:click', () => n.window.focus());

yurba.on('tray:menu', async ({ id }) => {
  if (id === 'show') n.window.focus();

  if (id === 'new') {
    n.window.focus();
    create();
  }

  if (id === 'quit') {
    await save();
    n.app.quit();
  }
});

(async () => {
  const info = await n.app.info();
  dataDir = info.paths.data;

  $('info').textContent = `${info.name} ${info.version} · data: ${info.paths.data}`;

  if (matchMedia('(prefers-color-scheme: dark)').matches) document.body.classList.add('dark');

  await load();
  if (!notes.length) await create('# Welcome\n\nThis is a sample YurbaNative app: a frameless Mica window, notes in files, dialogs and a tray icon.\n');

  const last = await n.store.get('last');
  open(notes.some((x) => x.name === last) ? last : notes[0].name);
})();
