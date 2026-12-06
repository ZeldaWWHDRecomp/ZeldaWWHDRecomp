# SPDX-License-Identifier: MPL-2.0
"""Mod stages: the stage's event list (event_list.dat) and map events (the stage.dzs EVNT chunk) for the gates that
show what a switch opened (docs/mod-stages.md "Gates and camera shots").

The game's gates order a stage event when their switch changes (fopAcM_orderOtherEventId): the shutters (Htobi1/2/3)
look up HYSDOOROPEN, R03DOOROPEN/CLOSE and R04DOOROPEN/CLOSE by name, the big gate (Htetu1) htetu1_open, the light
bridge (Gbrg00) EFFAPPEAR/BRIDGE_DISAPPEAR, the rising stairs (Msdan) "Msdan" or a map event, the drop ladder (Mhsg) a
map event (its event number byte indexes the stage.dzs EVNT table, whose entry names the event). Those events are in
their own dungeon's event list only: in another stage the name is not found, the gate orders event -1 and waits (a
shutter never opens). The template's event_list.dat is kept (its generic events: doors, chests, the fire's
fire_off_cam); this module adds the gates' events to it, replacing any of the template's of the same name.

event_list.dat (as the game's; d_event_data, the TWWHD Randomizer's filetypes/events.cpp): a 0x40-byte header of 7
(offset, count) pairs, then the pools: events (0xB0 bytes: name[32], index, 1, priority, 20 staff indices, staff count,
2 start flags, 3 end flags, the jingle byte, runtime), staff (0x50: name[32], 0, index, the flag it sets, type, first
cut, runtime), cuts (0x50: name[32], 0, index, 3 flags it waits for, the flag it sets, first property, next cut,
runtime), properties (0x40: name[32], index, type (0 floats, 1 vec3s, 3 ints, 4 a string), data index, count, next,
runtime), floats, integers, strings (each NUL-terminated and padded to 8). Flags are the event manager's (< 10240).

Each generated event is Nintendo's shape (HYSDOOROPEN, fire_off_cam, Msdan): a CAMERA staff whose UNITRANS cut moves
the camera to a point relative to the gate (RelActor @STARTER, RelUseMask --oo: centre and eye in the gate's frame, +z
the side its angle faces), Link waiting (001n_wait), a TIMEKEEPER that holds the shot, and the gate's own staff (a
shutter's WAIT, OPEN/CLOSE, WAIT cuts: the shutter only moves inside its event) or the dummy staff of actors that must
run during it (the stairs' steps, MsdanSb).
"""
import struct

HEADER = 0x40
EVENT, STAFF, CUT, PROP = 0xB0, 0x50, 0x50, 0x40
MAX_FLAGS = 0x2800
EVNT_ENTRY = 0x18
NONE = -1


class EventError(Exception):
    pass


def _cstr(b):
    return b.split(b'\0')[0].decode('latin1')


def _name(s, size=32):
    b = s.encode('ascii')
    if len(b) >= size:
        raise EventError('event name too long: %s' % s)
    return b + bytes(size - len(b))


class EventList:
    """an event_list.dat as its pools, every field kept: serialize() gives the parsed bytes back unchanged"""

    def __init__(self, data=None):
        self.events, self.staff, self.cuts, self.props = [], [], [], []
        self.floats, self.ints = [], []
        self.strings = bytearray()
        if data is not None:
            self._parse(bytes(data))

    def _parse(self, d):
        if len(d) < HEADER:
            raise EventError('the event list is too short')
        h = struct.unpack_from('>14I', d, 0)
        eo, ne, ao, na, co, nc, po, np_, fo, nf, io, ni, so, ss = h
        for off, n, size in ((eo, ne, EVENT), (ao, na, STAFF), (co, nc, CUT), (po, np_, PROP), (fo, nf, 4), (io, ni, 4), (so, ss, 1)):
            if off + n * size > len(d):
                raise EventError('the event list is cut short')
        for i in range(ne):
            o = eo + i * EVENT
            idx, u1, pri = struct.unpack_from('>iII', d, o + 32)
            staff = list(struct.unpack_from('>20i', d, o + 44))
            count, = struct.unpack_from('>I', d, o + 124)
            self.events.append({'name': _cstr(d[o:o + 32]), 'raw_name': d[o:o + 32], 'u1': u1, 'priority': pri, 'staff': staff[:count], 'staff_raw': staff,
                                'start': list(struct.unpack_from('>2i', d, o + 128)), 'end': list(struct.unpack_from('>3i', d, o + 136)),
                                'jingle': d[o + 148], 'tail': d[o + 149:o + EVENT], 'index': idx})
        for i in range(na):
            o = ao + i * STAFF
            sid, idx, fset, kind, first = struct.unpack_from('>Iiiii', d, o + 32)
            self.staff.append({'name': _cstr(d[o:o + 32]), 'raw_name': d[o:o + 32], 'sid': sid, 'index': idx, 'set': fset, 'type': kind, 'first': first,
                               'tail': d[o + 52:o + STAFF]})
        for i in range(nc):
            o = co + i * CUT
            dup, idx, f1, f2, f3, fset, fp, nx = struct.unpack_from('>Iiiiiiii', d, o + 32)
            self.cuts.append({'name': _cstr(d[o:o + 32]), 'raw_name': d[o:o + 32], 'dup': dup, 'index': idx, 'wait': [f1, f2, f3], 'set': fset, 'first': fp,
                              'next': nx, 'tail': d[o + 64:o + CUT]})
        for i in range(np_):
            o = po + i * PROP
            idx, kind, di, n, nx = struct.unpack_from('>iIIIi', d, o + 32)
            self.props.append({'name': _cstr(d[o:o + 32]), 'raw_name': d[o:o + 32], 'index': idx, 'type': kind, 'data': di, 'count': n, 'next': nx,
                               'tail': d[o + 52:o + PROP]})
        self.floats = list(struct.unpack_from('>%df' % nf, d, fo))
        self.float_raw = d[fo:fo + 4 * nf]
        self.ints = list(struct.unpack_from('>%di' % ni, d, io))
        self.strings = bytearray(d[so:so + ss])
        self.header_pad = d[56:64]
        self.trailer = d[so + ss:]

    # ---- reading --------------------------------------------------------------------------------------------
    def names(self):
        return [e['name'] for e in self.events]

    def find(self, name):
        for i, e in enumerate(self.events):
            if e['name'] == name:
                return i
        return -1

    def prop_value(self, p):
        if p['type'] == 0:
            return self.floats[p['data']:p['data'] + p['count']]
        if p['type'] == 1:
            return [tuple(self.floats[p['data'] + 3 * k:p['data'] + 3 * k + 3]) for k in range(p['count'])]
        if p['type'] == 3:
            return self.ints[p['data']:p['data'] + p['count']]
        if p['type'] == 4:
            return _cstr(bytes(self.strings[p['data']:p['data'] + max(p['count'], 1)]))
        raise EventError('unknown property type %d' % p['type'])

    def describe(self, name):
        """{'priority', 'jingle', 'start', 'end', 'staff': [{'name', 'type', 'cuts': [{'name', 'wait', 'set', 'props': {..}}]}]}"""
        i = self.find(name)
        if i < 0:
            return None
        e = self.events[i]
        out = {'priority': e['priority'], 'jingle': e['jingle'], 'start': e['start'], 'end': e['end'], 'staff': []}
        for si in e['staff']:
            s = self.staff[si]
            cuts, c = [], s['first']
            while c != NONE:
                cut = self.cuts[c]
                props, p = {}, cut['first']
                while p != NONE:
                    props[self.props[p]['name']] = self.prop_value(self.props[p])
                    p = self.props[p]['next']
                cuts.append({'name': cut['name'], 'wait': [f for f in cut['wait'] if f != NONE], 'set': cut['set'], 'props': props})
                c = cut['next']
            out['staff'].append({'name': s['name'], 'type': s['type'], 'cuts': cuts})
        return out

    def used_flags(self):
        used = set()
        for e in self.events:
            used.update(e['start'] + e['end'])
        for s in self.staff:
            used.add(s['set'])
        for c in self.cuts:
            used.update(c['wait'] + [c['set']])
        used.discard(NONE)
        return used

    # ---- writing --------------------------------------------------------------------------------------------
    def serialize(self):
        out = bytearray(HEADER)
        eo = len(out)
        for e in self.events:
            staff = e['staff_raw'] if 'staff_raw' in e and e['staff_raw'][:len(e['staff'])] == e['staff'] else e['staff'] + [NONE] * (20 - len(e['staff']))
            rec = e.get('raw_name') or _name(e['name'])
            rec += struct.pack('>iII20iI2i3iB', e['index'], e['u1'], e['priority'], *staff, len(e['staff']), *e['start'], *e['end'], e['jingle'])
            rec += e.get('tail', bytes(EVENT - len(rec)))
            out += rec
        ao = len(out)
        for s in self.staff:
            rec = (s.get('raw_name') or _name(s['name'])) + struct.pack('>Iiiii', s['sid'], s['index'], s['set'], s['type'], s['first'])
            out += rec + s.get('tail', bytes(STAFF - len(rec)))
        co = len(out)
        for c in self.cuts:
            rec = (c.get('raw_name') or _name(c['name'])) + struct.pack('>Iiiiiiii', c['dup'], c['index'], *c['wait'], c['set'], c['first'], c['next'])
            out += rec + c.get('tail', bytes(CUT - len(rec)))
        po = len(out)
        for p in self.props:
            rec = (p.get('raw_name') or _name(p['name'])) + struct.pack('>iIIIi', p['index'], p['type'], p['data'], p['count'], p['next'])
            out += rec + p.get('tail', bytes(PROP - len(rec)))
        fo = len(out)
        raw = getattr(self, 'float_raw', b'')
        out += raw + b''.join(struct.pack('>f', v) for v in self.floats[len(raw) // 4:])
        io = len(out)
        out += b''.join(struct.pack('>i', v) for v in self.ints)
        so = len(out)
        out += self.strings
        struct.pack_into('>14I', out, 0, eo, len(self.events), ao, len(self.staff), co, len(self.cuts), po, len(self.props), fo, len(self.floats),
                         io, len(self.ints), so, len(self.strings))
        out[56:64] = getattr(self, 'header_pad', bytes(8))
        out += getattr(self, 'trailer', b'')
        return bytes(out)

    def remove(self, name):
        """drops the event's record (its staff, cuts and properties stay in the pools, unreferenced: the game reaches them
        only through an event); the later events keep their records"""
        i = self.find(name)
        while i >= 0:
            del self.events[i]
            i = self.find(name)
        for k, e in enumerate(self.events):
            e['index'] = k

    def _string(self, s):
        b = s.encode('ascii') + b'\0'
        b += bytes(-len(b) % 8)
        at = len(self.strings)
        self.strings += b
        return at, len(b)

    def _props(self, props):
        """[(name, value)] -> the first property's index (values: a str, an int list, a float list or a vec3 list)"""
        first, prev = NONE, None
        for name, value in props:
            idx = len(self.props)
            if isinstance(value, str):
                kind, (data, count) = 4, self._string(value)
            elif value and isinstance(value[0], (tuple, list)):
                kind, data, count = 1, len(self.floats), len(value)
                for v in value:
                    self.floats.extend(float(c) for c in v)
            elif value and all(isinstance(v, int) for v in value):
                kind, data, count = 3, len(self.ints), len(value)
                self.ints.extend(value)
            else:
                kind, data, count = 0, len(self.floats), len(value)
                self.floats.extend(float(v) for v in value)
            self.props.append({'name': name, 'index': idx, 'type': kind, 'data': data, 'count': count, 'next': NONE})
            if prev is None:
                first = idx
            else:
                self.props[prev]['next'] = idx
            prev = idx
        return first

    def add(self, name, staff, end, priority=0, jingle=0, flags=None):
        """staff: [{'name', 'type', 'cuts': [{'name', 'wait': [flag..], 'set': flag, 'props': [(name, value)]}]}]; end:
        the flags that end the event. flags: an iterator of free flags (start flags and the staff's own come from it)."""
        if len(staff) > 20:
            raise EventError('an event has at most 20 staff')
        idx = len(self.events)
        ids = []
        for s in staff:
            first = NONE
            prev = None
            for c in s['cuts']:
                ci = len(self.cuts)
                wait = (list(c.get('wait', [])) + [NONE] * 3)[:3]
                self.cuts.append({'name': c['name'], 'dup': 0, 'index': ci, 'wait': wait, 'set': c['set'], 'first': self._props(c.get('props', [])),
                                  'next': NONE})
                if prev is None:
                    first = ci
                else:
                    self.cuts[prev]['next'] = ci
                prev = ci
            si = len(self.staff)
            self.staff.append({'name': s['name'], 'sid': 0, 'index': si, 'set': next(flags), 'type': s['type'], 'first': first})
            ids.append(si)
        start = [next(flags), next(flags)]
        self.events.append({'name': name, 'index': idx, 'u1': 1, 'priority': priority, 'staff': ids, 'start': start,
                            'end': (list(end) + [NONE] * 3)[:3], 'jingle': jingle})
        return idx

    def free_flags(self):
        used = self.used_flags()
        f = max(used) + 1 if used else 0
        while True:
            while f in used:
                f += 1
            if f >= MAX_FLAGS:
                raise EventError('the event list has no free flags left')
            used.add(f)
            yield f


# ---- the gates' events ----------------------------------------------------------------------------------------

def gate_event(lst, spec, flags):
    """adds one gate event to `lst` from a recipe event spec:
      {"name": "HYSDOOROPEN", "center": [x, y, z], "eye": [x, y, z] (the gate's frame), "move": frames (the camera's
       travel), "hold": frames (the shot after the camera arrives), "fovy": 60, "priority": 0, "jingle": 0,
       "staff": {"name": "Htobi1", "actions": ["OPEN"]} (the gate's own cuts, a shutter's; "type": 0, an actor the event
       finds by its name, or 10 for a staff the starting actor reads itself, as a crystal switch's SWITCH) or absent,
       "dummies": ["MsdanSb"] (actors that must run during the event)}
    The camera's UNITRANS cut sets a flag when it arrives; the gate's actions start then (a cut with start flags begins
    as soon as they are set, one without them when the cut before it ends); the TIMEKEEPER counts `hold` frames from the
    end of the gate's last action (from the camera's arrival without a gate staff); the gate's last WAIT waits for the
    count, and the event ends with it (or with the count)."""
    cam_end, count_end = next(flags), next(flags)
    staff = []
    move = max(1, int(spec.get('move', 30)))
    hold = max(1, int(spec.get('hold', 30)))
    cam_props = [('RelActor', '@STARTER'), ('RelUseMask', '--oo'), ('Center', [tuple(spec['center'])]), ('Eye', [tuple(spec['eye'])]),
                 ('Fovy', [float(spec.get('fovy', 60))]), ('Timer', [move]), ('BGCheck', [3])]
    staff.append({'name': 'CAMERA', 'type': 2, 'cuts': [{'name': 'UNITRANS', 'set': cam_end, 'props': cam_props}]})
    gs = spec.get('staff')
    gate = None
    count_after = cam_end
    if gs:
        # the gate's cuts: WAIT, its actions (the first when the camera has arrived, each after the one before: a cut
        # without start flags waits for the previous cut's end), then a WAIT for the hold; the hold counts from the end
        # of its last action (as fire_off_cam's TIMEKEEPER counts from the fire's OFF)
        cuts = [{'name': 'WAIT', 'set': next(flags)}]
        for k, act in enumerate(gs['actions']):
            cuts.append({'name': act, 'wait': [cam_end] if k == 0 else [], 'set': next(flags)})
        count_after = cuts[-1]['set']
        cuts.append({'name': 'WAIT', 'wait': [count_end], 'set': next(flags)})
        gate = {'name': gs['name'], 'type': int(gs.get('type', 0)), 'cuts': cuts}
    # a staff's first cut starts with the event whatever its start flags (only the cuts after it check them,
    # dEvDtBase_c::advanceCutLocal): the TIMEKEEPER waits in a WAIT first, as fire_off_cam's does
    staff.append({'name': 'TIMEKEEPER', 'type': 4, 'cuts': [{'name': 'WAIT', 'set': next(flags)},
                                                          {'name': 'COUNTDOWN', 'wait': [count_after], 'set': count_end, 'props': [('Timer', [hold])]}]})
    staff.append({'name': 'Link', 'type': 0, 'cuts': [{'name': '001n_wait', 'set': next(flags)}]})
    end = [count_end]
    if gate:
        staff.append(gate)
        end = [gate['cuts'][-1]['set']]
    for d in spec.get('dummies', []):
        staff.append({'name': d, 'type': 1, 'cuts': [{'name': 'dummy', 'set': next(flags)}]})
    return lst.add(spec['name'], staff, end, int(spec.get('priority', 0)), int(spec.get('jingle', 0)), flags)


# ---- the searchlight's catch ---------------------------------------------------------------------------------
# The Forsaken Fortress's searchlight (Search, d_a_obj_search) orders one of three events by name when it has found
# Link (modeFind: "Search_Light_Find", with Link in a barrel "Search_Light_Find_With_Barrel", with his back to a wall
# "Search_Light_Find_Wall") and changes the stage when it ends. Only the fortress's stage (MajyuE) has them. These are
# Nintendo's, as MajyuE's event_list.dat has them: Link's cuts one after the other, the camera above and behind him
# (UNITRANS relative to @PLAYER, centre 0,20,0, eye 10,600,700, fovy 60, 90 frames), a TIMEKEEPER whose count ends the
# event, and the light's own staff (Search: Find, which the light ends itself each step).
SEARCH_EVENTS = {
    'find': ('Search_Light_Find', ['001n_wait', '015laround', '013holdup'], [90]),
    'barrel': ('Search_Light_Find_With_Barrel', ['001n_wait'], [90]),
    'wall': ('Search_Light_Find_Wall', ['013holdup'], [30, 60]),
}


def search_event(lst, spec, flags):
    """adds one of the searchlight's catch events to `lst`: {"name": ..., "search": "find" | "barrel" | "wall"}"""
    name, link_cuts, counts = SEARCH_EVENTS[spec['search']]
    if spec['name'] != name:
        raise EventError('the searchlight\'s %s event is named %s' % (spec['search'], name))
    cam = [('RelActor', '@PLAYER'), ('RelUseMask', '--on'), ('Center', [(0.0, 20.0, 0.0)]), ('Eye', [(10.0, 600.0, 700.0)]),
           ('Fovy', [60.0]), ('Timer', [90]), ('BGCheck', [2])]
    timer = [{'name': 'COUNTDOWN', 'set': next(flags), 'props': [('Timer', [n])]} for n in counts]
    staff = [{'name': 'Link', 'type': 0, 'cuts': [{'name': c, 'set': next(flags)} for c in link_cuts]},
             {'name': 'CAMERA', 'type': 2, 'cuts': [{'name': 'UNITRANS', 'set': next(flags), 'props': cam}]},
             {'name': 'TIMEKEEPER', 'type': 4, 'cuts': timer},
             {'name': 'Search', 'type': 0, 'cuts': [{'name': 'Find', 'set': next(flags)}]}]
    return lst.add(name, staff, [timer[-1]['set']], 0, 0, flags)


def merge_events(event_list_dat, specs):
    """the template's event_list.dat with the recipe's gate events added (a template event of the same name dropped
    first, so the game finds the new one). Returns (bytes, {name: index})."""
    lst = EventList(event_list_dat)
    for s in specs:
        lst.remove(s['name'])
    flags = lst.free_flags()
    idx = {}
    for s in specs:
        if s['name'] in idx:
            raise EventError('two gate events named %s' % s['name'])
        idx[s['name']] = search_event(lst, s, flags) if 'search' in s else gate_event(lst, s, flags)
    return lst.serialize(), idx


def evnt_entry(name):
    """a stage.dzs EVNT entry (dStage_Event_dt_c, 0x18 bytes): no next event (0xFF), the name (up to 14 characters), no
    map tool camera, no duration, 0, no spawn switch, no room, padding; as the game's own entries"""
    b = name.encode('ascii')
    if not 0 < len(b) <= 14:
        raise EventError('a map event name is 1 to 14 characters: %s' % name)
    return b'\xff' + b + bytes(15 - len(b)) + bytes((0xFF, 0xFF, 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF))


def read_evnt(data, count):
    return [_cstr(data[i * EVNT_ENTRY + 1:i * EVNT_ENTRY + 16]) for i in range(count)]
