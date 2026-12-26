#ifndef AP_SOLO_TRACK_VISIBILITY_HPP
#define AP_SOLO_TRACK_VISIBILITY_HPP

// This client-side adapter runs inside the existing isolated Python child.
// Filter before the wrapper reduces verified descriptors to rows without pins.
// The wrapper supplied by the apworld and existing room files stay on disk.
static constexpr char kSoloTrackVisibility[] = R"PY(
import copy
import errno
import json
import os
import re
import runpy
import shutil
import sys
import tempfile
import uuid

script, hashes = sys.argv[1:3]
sys.argv = [script, *sys.argv[3:]]
# Expanded passes the global flag before the command. Keep it out of the
# verb and sidecar slots until the adapter has rewritten the export command.
expanded = sys.argv[1:2] == ['--track-folders']
if expanded:
    sys.argv.pop(1)
hidden_hashes = set(hashes.split(','))
main = runpy.run_path(script)['main']
scope = main.__globals__
descriptor_sources = scope['_descriptor_sources']
apply_tracks = scope['apply_tracks']

def is_hidden(descriptor):
    files = descriptor.get('files') if isinstance(descriptor, dict) else None
    return isinstance(files, list) and any(
        isinstance(pin, dict) and pin.get('role') == 'lev'
        and isinstance(pin.get('sha256'), str) and pin['sha256'] in hidden_hashes
        for pin in files
    )

def visible_sources(paths):
    return [(d, source) for d, source in descriptor_sources(paths) if not is_hidden(d)]

def yaml_names(descriptor, descriptors):
    # Newer wrappers resolve aliases with the same precedence as generation.
    resolve = scope.get('_yaml_pick_names')
    if resolve:
        return resolve(descriptor, descriptors, [descriptor])
    return {name for name in (descriptor.get('content_id'), descriptor.get('display_name'))
            if isinstance(name, str)}

def enabled_names(setting, names):
    if isinstance(setting, str):
        setting = [name.strip() for name in setting.split(',')]
    if not isinstance(setting, (list, tuple, set, frozenset)) or 'all' in setting:
        return names
    return {name for name in setting if isinstance(name, str) and name in names}

def matches_bundled_cortex(entry):
    if not isinstance(entry, dict):
        return False
    try:
        packages = scope['_world_module']('custom_packages')
        cortex = scope['_world_module']('cortex_vortex')
        return cortex.bundled_copy(packages.yaml_track_entry(entry, 'custom_tracks'))
    except (AttributeError, ValueError, KeyError, IndexError, TypeError):
        return False

def repair_legacy_cortex(doc):
    section = scope['_section'](doc)
    entries = section.get('custom_tracks')
    if not isinstance(entries, list):
        return doc
    candidates = [d for d in entries if isinstance(d, dict) and
                  d.get('track_key', d.get('content_id')) == 'cortex-vortex']
    if not candidates:
        return doc
    vortex = scope['_world_module']('cortex_vortex')
    lev = getattr(vortex, 'CORTEX_RELIC_LEV_SHA256', None)
    vrm = getattr(vortex, 'CORTEX_RELIC_VRM_SHA256', None)
    if not lev or not vrm:
        return doc
    relic_levs = (lev, getattr(vortex, 'CORTEX_PREVIOUS_RELIC_LEV_SHA256', lev))
    relic_only = []
    for entry in candidates:
        files = entry.get('files')
        if isinstance(files, list) and all(isinstance(pin, dict) for pin in files):
            if [(pin.get('role'), pin.get('sha256')) for pin in files] in [
                    [('lev', known), ('vrm', vrm)] for known in relic_levs]:
                relic_only.append(entry)
    if not relic_only:
        return doc
    names = set().union(*(yaml_names(entry, entries) for entry in relic_only))
    doc = copy.deepcopy(doc)
    section = scope['_section'](doc)
    remaining = [entry for entry in section['custom_tracks'] if entry not in relic_only]
    if remaining:
        section['custom_tracks'] = remaining
    else:
        section.pop('custom_tracks')
    required = section.get('required_entries')
    if isinstance(required, list) and any(isinstance(name, str) and name in names for name in required):
        section['required_entries'] = [name for name in required if not isinstance(name, str) or name not in names]
        section['cortex_vortex_track'] = 'own_pad'
    elif not scope['_cortex_pick'](section):
        section['cortex_vortex_track'] = 'in_pool'
    modes = section.get('track_modes')
    if isinstance(modes, dict):
        scope['_world_module']('content_plan').move_bundled_cortex_modes(modes, names)
    return doc

def apply_visible_tracks(paths, doc, assets, picked, guaranteed, page=False):
    section = scope['_section'](doc)
    remove_bundle = page and scope.get('CORTEX_ID') not in picked and scope['_cortex_pick'](section)
    descriptors = section.get('custom_tracks')
    if isinstance(descriptors, list):
        removed = [d for d in descriptors if is_hidden(d) or (remove_bundle and matches_bundled_cortex(d))]
        if removed:
            kept = [d for d in descriptors if d not in removed]
            plan = scope['_world_module']('content_plan')
            retail = set(plan.RETAIL.values())
            required_names = enabled_names(section.get('retail_tracks'), retail)
            if section.get('crystal_challenge_count') not in (0, '0'):
                arenas = set(plan.arena_content.ARENAS.values())
                required_names = required_names | enabled_names(section.get('crystal_arenas'), arenas)
            mode_names = {'default'} | retail
            if scope['_cortex_pick'](section):
                mode_names.add('Cortex Vortex')
            shared_names = set()
            for d in kept:
                if isinstance(d, dict):
                    shared_names.update(yaml_names(d, descriptors))
            names = set().union(*(yaml_names(d, descriptors) for d in removed)) - shared_names
            removed_required = names - required_names
            doc = copy.deepcopy(doc)
            section = scope['_section'](doc)
            if kept:
                section['custom_tracks'] = copy.deepcopy(kept)
            else:
                section.pop('custom_tracks', None)
            if isinstance(section.get('required_entries'), list):
                section['required_entries'] = [
                    name for name in section['required_entries']
                    if not isinstance(name, str) or name not in removed_required
                ]
            if isinstance(section.get('track_modes'), dict):
                for name in names - mode_names:
                    section['track_modes'].pop(name, None)
    doc = apply_tracks(paths, doc, assets, picked, guaranteed, page)
    modes = scope['_section'](doc).get('track_modes')
    if remove_bundle and isinstance(modes, dict) and 'Cortex Vortex' in modes:
        remaining = scope['_custom_tracks'](doc)
        if not any(isinstance(d, dict) and 'Cortex Vortex' in yaml_names(d, remaining) for d in remaining):
            modes.pop('Cortex Vortex')
    return doc

scope['_descriptor_sources'] = visible_sources
scope['apply_tracks'] = apply_visible_tracks
if 'read_player_yaml' in scope:
    original_read_yaml = scope['read_player_yaml']
    scope['read_player_yaml'] = lambda path: repair_legacy_cortex(original_read_yaml(path))
if '_prepare_document' in scope:
    prepare_document = scope['_prepare_document']

    def prepare_room_document(paths, original, source, name, settings, stamp, tracks):
        # Multiworld runtimes also pass parsed documents directly to preparation.
        # Keep the caller's original intact for its byte-preserving YAML comparison.
        return prepare_document(paths, repair_legacy_cortex(original), source, name, settings, stamp, tracks)

    scope['_prepare_document'] = prepare_room_document

def publish_yaml(staging, path):
    if os.name == 'nt':
        os.rename(staging, path)  # Windows rename refuses an existing destination.
        return
    if sys.platform.startswith('linux'):
        import ctypes
        libc = ctypes.CDLL(None, use_errno=True)
        rename = getattr(libc, 'renameat2', None)
        if rename is not None:
            # AT_FDCWD and RENAME_NOREPLACE. No hard link is needed on exFAT.
            if rename(-100, os.fsencode(staging), -100, os.fsencode(path), 1) == 0:
                return
            error = ctypes.get_errno()
            if error not in (errno.ENOSYS, errno.EINVAL, errno.EOPNOTSUPP):
                raise OSError(error, os.strerror(error), path)
    os.link(staging, path)  # POSIX rename alone would replace an existing destination.

def write_host_yaml(paths, docs, folder, prefix):
    for doc in docs:
        for entry in scope['_custom_tracks'](doc):
            if isinstance(entry, dict) and 'content_id' in entry and 'track_key' not in entry:
                entry['track_key'] = entry.pop('content_id')
    paths.check_one(folder)
    os.makedirs(folder, exist_ok=True)
    scope['clear_tmp'](paths)
    fd, staging = tempfile.mkstemp(prefix=prefix, suffix='.yaml', dir=paths.tmp)
    os.close(fd)
    path = os.path.join(folder, os.path.basename(staging))
    try:
        if len(docs) == 1:
            scope['dump_yaml'](docs[0], staging)
        else:
            import yaml
            with open(staging, 'w', encoding='utf-8') as stream:
                yaml.safe_dump_all(docs, stream, sort_keys=False, allow_unicode=True)
        publish_yaml(staging, path)
    except OSError as error:
        raise scope['SoloError']('export', f'Could not save the YAML. {error.strerror or error}') from error
    finally:
        if os.path.exists(staging):
            os.unlink(staging)
    return {'yaml_path': path}

def require_export_runtime():
    cortex = scope['_world_module']('cortex_vortex')
    if not hasattr(cortex, 'CORTEX_RELIC_VRM_SHA256') or '_carry_relic_pair' not in scope:
        raise scope['SoloError']('export', 'Update the client with its matching Play Solo runtime and apworld to export YAML.')
    return cortex

def prepare_export_document(paths, original, source, name, settings, stamp, tracks):
    doc = scope['apply_overrides'](repair_legacy_cortex(original), name, settings)
    # Match generation before merging library pins. A shorthand key and
    # its installed descriptor refer to the same entry.
    if '_expand_track_keys' in scope:
        scope['_expand_track_keys'](doc[scope['GAME']], source)
    for key in ('track_fill', 'placed_track_letters'):
        doc[scope['GAME']].pop(key, None)
    if scope.get('_is_custom_chaos') and scope['_is_custom_chaos'](paths, source):
        doc = scope['_apply_custom_chaos'](paths, doc, tracks)
    else:
        doc = apply_visible_tracks(paths, doc, tracks['assets'], tracks['picked'],
                                   tracks['guaranteed'], tracks['page'])
    if stamp or (getattr(paths, 'presets', None) and
                 os.path.realpath(source).startswith(os.path.realpath(paths.presets) + os.sep)):
        doc = scope['stamp_requires'](doc)
    return doc

def save_current_setup(paths, source, name, settings, stamp, seed, preset, apworld_sha, tracks, players_file=None):
    require_export_runtime()
    if 'prepared_players' in scope:
        # Use the runtime's player order, input validation and multi-document support.
        # A YAML for a hosted room keeps its own DeathLink and accessibility settings.
        scope['_prepare_document'] = prepare_export_document
        with scope['prepared_players'](paths, source, name, settings, stamp, tracks, players_file) as (docs, _, _names):
            return write_host_yaml(paths, docs, paths.yamls, 'room-')
    doc = prepare_export_document(paths, scope['read_player_yaml'](source), source, name, settings, stamp, tracks)
    return write_host_yaml(paths, [doc], paths.yamls, 'room-')

def revision_order(revision):
    version = revision.split('+', 1)[0]
    base, sep, prerelease = version.partition('-')
    if not re.fullmatch(r'[0-9]+\.[0-9]+\.[0-9]+', base):
        return (), False, ((1, revision),)
    suffix = tuple((0, int(part)) if part.isdigit() else (1, part)
                   for part in prerelease.split('.'))
    return tuple(map(int, base.split('.'))), not sep, suffix

def bundled_cortex(assets, targets, cortex, loose=None):
    """The bundled track has no package manifest, but the apworld recognizes
    its official main and Relic pins and restores its bundled track record."""
    plan = scope['_world_module']('content_plan')
    folder = os.path.join(assets, 'tracks', scope['CORTEX_FOLDER'])
    try:
        hashes = (cortex.CORTEX_LEV_SHA256, cortex.CORTEX_VRM_SHA256,
                  cortex.CORTEX_RELIC_LEV_SHA256, cortex.CORTEX_RELIC_VRM_SHA256)
        pins = []
        if loose is not None:
            for (role, _, size), digest in zip(scope['CORTEX_PINS'], hashes):
                pins.append(dict(role=role, sha256=digest, bytes=size, format='ctr-' + role, format_version=1))
            if not loose.has(pins):
                return None
        else:
            with os.scandir(folder) as scan:
                files = {entry.name.lower(): entry for entry in scan if entry.is_file(follow_symlinks=False)}
            for filename, digest in zip(scope['CORTEX_FILES'], hashes):
                entry = files[filename]
                if scope['sha256_file'](entry.path) != digest:
                    return None
                role = filename.rsplit('.', 1)[1]
                pins.append(dict(role=role, sha256=digest, bytes=entry.stat().st_size,
                                 format='ctr-' + role, format_version=1))
    except (KeyError, OSError):
        return None
    return dict(id='package/cortex-vortex/1.2.0', content_id=cortex.CORTEX_TRACK_KEY,
                uuid=str(uuid.uuid5(uuid.NAMESPACE_URL, 'https://www.projectsaphi.com/tracks/44#1.2.0')),
                revision='1.2.0', display_name=cortex.CORTEX_VORTEX, author='Lockheart', laps=plan.CORTEX_LAPS,
                capabilities=dict(arcade=True, time_trial=True, ctr_tokens=True, relic=True, wumpa=True),
                files=pins[:2], relic_files=pins[2:], relic_revision='1.2.0-relic', relic_targets=targets, evidence=[])

def relic_pair_ready(assets, entry):
    root = os.path.join(assets, 'tracks')
    files = entry['relic_files']
    revision = entry.get('relic_revision', entry['revision'])
    if revision in scope['_installed_versions_by_pins'](root, files):
        return True
    keys = scope['_world_module']('destinations').equivalent_track_keys(entry['content_id'])
    folders = [os.path.join(root, folder, 'original') for key in keys for folder in (key, f'{key}-{revision}')]
    return all(scope['_pinned_file'](folders, pin) for pin in files)

def save_ready_tracks(paths, assets, picked, guaranteed, name):
    vortex = require_export_runtime()
    world_module = scope['_world_module']
    packages = world_module('custom_packages')
    known = world_module('content_plan').PACKAGES
    with open(track_source_file, encoding='utf-8') as source:
        sources = json.load(source)
    fallback = set(sources['fallback'])
    selection = sources.get('collection')

    def identity(entry):
        files = entry['files'] + entry.get('relic_files', [])
        return (':'.join(pin['sha256'] for pin in files), entry['revision'])

    wanted = {(row['files'], row['revision']): row['title']
              for row in selection['tracks']} if selection else {}

    def downloadable(pins):
        lev, vrm = pins
        key = lev['sha256'] + ':' + vrm['sha256']
        if key not in sources['registry']:
            return key in fallback
        return [lev['bytes'], vrm['bytes'], True] in sources['registry'][key]

    candidates = scope['installed_tracks'](paths, assets)
    candidates.sort(key=lambda row: ('relic_files' in row['descriptor'], revision_order(row['revision']),
                                    row['id']), reverse=True)
    loose = scope['_loose_tracks'](paths, assets) if expanded else None
    enabled = set(sources.get('enabled', ()))
    def verified(entry):
        if not expanded:
            return True
        main = ':'.join(f['sha256'] for f in entry['files'])
        relic = ':'.join(f['sha256'] for f in entry.get('relic_files', []))
        return (main in enabled and (not relic or (relic in enabled and loose.has(entry['relic_files'])))
                and sources['split'].get(main, relic) == relic)

    cortex = bundled_cortex(assets, cortex_targets, vortex, loose)
    if cortex and not verified(cortex):
        cortex = None
    if selection and cortex and identity(cortex) not in wanted:
        cortex = None
    entries = [cortex] if cortex else []
    omitted = 0
    for row in candidates:
        entry = row['descriptor']
        if selection and identity(entry) not in wanted:
            continue
        if not verified(entry):
            omitted += 1
            continue
        if (entry['files'][0]['sha256'] in (vortex.CORTEX_LEV_SHA256, vortex.CORTEX_RELIC_LEV_SHA256,
                                            getattr(vortex, 'CORTEX_PREVIOUS_LEV_SHA256', None),
                                            getattr(vortex, 'CORTEX_PREVIOUS_RELIC_LEV_SHA256', None))
                and 'relic_files' not in entry):
            omitted += 1
            scope['_note'](f"{row['display_name']} {row['revision']}: use the merged Cortex Vortex build")
            continue
        lev, vrm = entry['files']
        patch = sources['patches'].get(lev['sha256'] + ':' + vrm['sha256'])
        public = (downloadable(entry['files']) or entry.get('locator', {}).get('source_url')
                  or any(scope['_same_package'](entry, package) for package in known))
        if patch and not public:
            entry = dict(entry, locator=patch)
            public = True
        if 'relic_files' in entry:
            public = public and downloadable(entry['relic_files'])
        if not row['seed_usable'] or not public:
            omitted += 1
            scope['_note'](f"{row['display_name']} {row['revision']}: no Adventure mode or public source")
            continue
        if 'relic_files' in entry and not expanded and not relic_pair_ready(assets, entry):
            omitted += 1
            scope['_note'](f"{row['display_name']} {row['revision']}: the Relic pair is missing or differs from its pins")
            continue
        try:
            packages.admit_all([*entries, entry])
        except ValueError as error:
            omitted += 1
            scope['_note'](f"{row['display_name']} {row['revision']}: {error}")
            continue
        entries.append(entry)
    if selection:
        kept = {identity(entry) for entry in entries}
        missing = [title for key, title in wanted.items() if key not in kept]
        if missing:
            raise scope['SoloError']('track', f"{missing[0]} cannot be exported. Check its version, files, race modes and source. No YAML saved.")
    if not entries:
        raise scope['SoloError']('track', 'No Ready tracks with a public source can be exported.')
    entries.sort(key=lambda entry: entry['content_id'])
    game = scope['GAME']
    doc = {'name': name or 'Player', 'game': game,
           game: {'accessibility': 'full', 'custom_tracks': entries}}
    if cortex:
        doc[game]['cortex_vortex_track'] = 'in_pool'
    if selection and selection['solo']:
        label = re.sub(r'[^a-zA-Z0-9_-]+', '-', selection['name']).strip('-')
        result = write_host_yaml(paths, [doc], paths.yamls, 'collection-' + label + '-')
    else:
        result = write_host_yaml(paths, [doc], os.path.join(paths.solo, 'exports'), 'ready-tracks-')
    return dict(result, exported=len(entries), omitted=omitted)

# Use the bundled wrapper's parser, version check and isolated world bootstrap.
# The native client owns the export commands, so the same apworld can generate
# the output through Archipelago without carrying any new generator code.
export_home = None
startup_folder = os.getcwd()
if sys.argv[1:2] in (['export-room-yaml'], ['export-ready-yaml']) and 'bootstrap_core' in scope:
    original_bootstrap = scope['bootstrap_core']

    def bootstrap_export(paths, load_worlds):
        global export_home
        # Keep two clients from sharing the wrapper's ctr.apworld.tmp.
        export_home = tempfile.mkdtemp(prefix='export-world-', dir=paths.tmp)
        paths.ap_home = export_home
        return original_bootstrap(paths, load_worlds)

    scope['bootstrap_core'] = bootstrap_export

if sys.argv[1:2] == ['export-room-yaml']:
    sys.argv[1] = 'generate'
    scope['generate'] = save_current_setup
elif sys.argv[1:2] == ['export-ready-yaml']:
    cortex_targets = dict(zip(('sapphire', 'gold', 'platinum'), json.loads(sys.argv.pop(2))))
    track_source_file = sys.argv.pop(2)
    sys.argv[1] = 'save-room-yaml'
    scope['save_room_yaml'] = save_ready_tracks
if expanded:
    if sys.argv[1:2] == ['tracks']:
        installed = scope['installed_tracks']

        def collection_tracks(paths, assets, listed=()):
            rows = installed(paths, assets, listed)
            for row in rows:
                descriptor = row['descriptor']
                pins = descriptor['files'] + descriptor.get('relic_files', [])
                row['collection_files'] = ':'.join(pin['sha256'] for pin in pins)
            return rows

        scope['installed_tracks'] = collection_tracks
    sys.argv.insert(1, '--track-folders')
try:
    sys.exit(main())
finally:
    if export_home:
        os.chdir(startup_folder)
        shutil.rmtree(export_home, ignore_errors=True)
)PY";

#endif
