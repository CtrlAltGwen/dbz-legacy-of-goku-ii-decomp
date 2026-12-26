"""Script expressions: bytes read by 08008308 <-> readable text.

The evaluator is a stack machine. Expressions are written here like C:

    if (zone == 6 && flag(212)) { return 4; }
    play_volume(43, 3); reg0 = reg0 + 1;

- `return a, b;` leaves values on the stack, then ends (0x11). In a "compute" command,
  a single value becomes the index of the next command.
- `value a;` at the end of a block leaves the value on the stack without ending.
- `if (c) { } else { }` and `repeat (n) { }` are jumps 12/13 and loop 1B/1C.
- Names come from table 0802A1A0 (src/gameplay/script_reads.c).
- `bytes 02 0B 11;` keeps code that does not read back identically (none so far).

The assembler follows the rules of the original compiler: neighboring constants grouped by 1D,
a single constant from 0 to 255 by 00, any other constant by 01.
"""
import re

# Table 0802A1A0: name, arguments popped, values returned.
_READS = """
reg0 0 1|reg1 0 1|reg2 0 1|reg3 0 1|ctx0 0 1|ctx1 0 1|ctx2 0 1|ctx3 0 1
zone 0 1|room 0 1|variant 0 1|character 0 1|character_name 0 1|hp 0 1|hp_max 0 1|ki 0 1
ki_max 0 1|random 1 1|chance 1 1|flag 1 1|not_flag 1 1|item_count 1 1|level 1 1|query_915a 2 1
hide_layer 1 0|show_layer 1 0|give_item 1 0|set_flag 1 0|clear_flag 1 0|event4_on 1 0|event4_off 1 0|pan 3 0
pan_actor 2 0|follow 1 0|save_map 0 0|map_mode1 5 0|map_mode0 5 0|restore_map 0 0|enter_fade 5 0|enter_direct 5 0
fade_out 1 0|fade_in 1 0|scene_25474 1 0|scene_2590c 1 0|scene_24c18 1 0|obj_palette 0 0|play_sound 1 0|stop_sound 1 0
stop_sounds 0 0|music 1 0|stop_music 0 0|spawn 3 0|effect_24f1c 1 0|effect_point 3 0|effect_24d04 3 0|effect_262f4 2 0
effect_target 2 0|effect_2606c 2 0|effect_24d1c 2 0|old_special 2 0|effect_25708 1 0|old_follow 2 0|effect_25290 3 0|begin_effects 0 0
end_effects 0 0|shake 2 0|old_image 1 0|scene_26148 0 0|scene_241b8 1 0|scene_25d00 1 0|switch_reset 1 0|free_cells 4 0
block_cells 4 0|change_form 2 0|map_reset 0 0|character_name_upper 0 1|take_item 1 0|take_items 2 0|layer_control 2 0|set_bit0 1 0
set_bit1 1 0|clear_bit1 1 0|set_bit5 1 0|set_ability 2 0|map_arg 1 0|indicator 1 0|toggle 1 0|spawn_16042 1 0
event16 0 0|effect_target_point 4 0|indicator_args 3 0|clear_bit0 1 0|spawn_16042_5c 1 0|effect_default 1 0|effect_25098 3 0|effect_2527c 1 0
effect_259c4 3 0|scene_2478c 0 0|raise_level 2 0|effect_24ef4 4 0|effect_256e0 3 0|spawn_small 2 0|spawn_large 2 0|spawn_rect 4 0
replace_actor 2 0|hp_of 1 1|ki_of 1 1|hp_max_of 1 1|ki_max_of 1 1|set_hp 2 0|set_ki 2 0|play_volume 2 0
effect_256f4 2 0|party_bit2 0 0|party_bit3 0 0|switch_player 1 0|reset_forms 0 0|free_middle 4 0|block_middle 4 0|camera_default 0 0
spawn_16a14 2 0|effect_26394 2 0|map_off 0 0|map_on 0 0|spawn_15d98 3 0|scene_24344 0 0|transformed 0 1|map_spawn 1 0
party_args 2 0|byte0 0 1|spawn_1b0f4 0 0|byte1 0 1|byte2 0 1|byte3 0 1|effect_25a00 3 0|effect_259d8 5 0
effect_250ac 4 0|effect_256cc 2 0|reset 0 0|active_arg 1 0|effect_259ec 2 0|mark_id 1 0|effect_25084 3 0|pack_position 1 1
unpack_position 2 0|effect_25d94 3 0
"""
READS = [(n, int(a), int(s)) for n, a, s in
         (x.split() for x in _READS.strip().replace("\n", "|").split("|"))]
assert len(READS) == 146
NUMBER = {n: i for i, (n, _, _) in enumerate(READS)}
assert len(NUMBER) == 146
OPERATORS = {0x04: ("&&", 2), 0x05: ("||", 1), 0x07: ("+", 5), 0x08: ("-", 5), 0x09: ("*", 6),
             0x0A: ("/", 6), 0x0B: ("==", 3), 0x0C: ("!=", 3), 0x0D: (">", 4), 0x0E: (">=", 4),
             0x0F: ("<", 4), 0x10: ("<=", 4)}
CODES = {s: (o, p) for o, (s, p) in OPERATORS.items()}


class Error(ValueError):
    pass


def _number(data, p):
    x = 0
    while True:
        c = data[p]
        p += 1
        x = (x << 7) | (c & 0x7F)
        if not c & 0x80:
            return (-(x >> 1) if x & 1 else x >> 1), p


def _encode_number(n):
    x = -n * 2 + 1 if n < 0 else n * 2
    if not 0 <= x < 1 << 32:
        raise Error(f"number out of range: {n}")
    out = [x & 0x7F]
    while x := x >> 7:
        out.append(0x80 | x & 0x7F)
    return bytes(reversed(out))


def split_code(data, p):
    """Instructions [(position, code, argument)] and the position after the final 11."""
    out, far = [], p
    while True:
        start, o = p, data[p]
        p += 1
        arg = None
        if o in (0, 2, 3, 0x12, 0x13) or 0x15 <= o <= 0x1A or o == 0x1C:
            arg = data[p]
            p += 1
            if o in (0x12, 0x13):
                far = max(far, p + arg)
            if o == 2 and arg >= 146 or o == 3 and arg >= 17:
                raise Error(f"unknown variable {arg}")
        elif o == 1:
            arg, p = _number(data, p)
        elif o == 0x1D:
            n, arg = data[p], []
            p += 1
            for _ in range(n or 1):
                x, p = _number(data, p)
                arg.append(x)
        elif o > 0x1D:
            raise Error(f"code {o:02X} unknown")
        out.append((start, o, arg))
        if o == 0x11 and start >= far:
            return out, p


# --- Disassembly ---

def _block(ins, start, end, positions, depth):
    """Translate the instructions in [start, end[ into lines. The stack must be empty at both ends."""
    stack, lines, i = [], [], start
    margin = "    " * depth

    def unstack():
        if not stack:
            raise Error("empty stack")
        return stack.pop()

    def instruction(text):
        if stack:
            raise Error("statement inside an expression")
        lines.append(margin + text)

    while i < end:
        _, o, arg = ins[i]
        i += 1
        if o in (0, 1):
            stack.append((str(arg), 9))
        elif o == 0x1D:
            stack.extend((str(x), 9) for x in arg)
        elif o == 2:
            name, n, returns = READS[arg]
            args = [unstack()[0] for _ in range(n)][::-1]
            text = name if returns and not n else f"{name}({', '.join(args)})"
            if returns:
                stack.append((text, 9))
            else:
                instruction(text + ";")
        elif o == 3:
            value = unstack()[0]
            instruction(f"{READS[arg][0]} = {value};")
        elif o in OPERATORS:
            symbol, rank = OPERATORS[o]
            (b, rb), (a, ra) = unstack(), unstack()
            a = f"({a})" if ra < rank else a
            b = f"({b})" if rb <= rank else b
            stack.append((f"{a} {symbol} {b}", rank))
        elif o == 6:
            a, ra = unstack()
            stack.append((f"-({a})" if ra < 9 or a[0] == "-" else f"-{a}", 8))
        elif o == 0x11:
            if i == len(ins) and not stack and depth == 0:
                break  # natural end
            text = "return" + (" " + ", ".join(t for t, _ in stack) if stack else "") + ";"
            stack.clear()
            instruction(text)
        elif o == 0x13:
            condition = unstack()[0]
            target = positions.get(ins[i - 1][0] + 2 + arg)
            if target is None or target > end:
                raise Error("jump out of the block")
            other, last = None, ins[target - 1]
            if target > i and last[1] == 0x12:
                other = positions.get(last[0] + 2 + last[2])
                if other is None or other > end or other < target:
                    raise Error("jump out of the block")
            instruction(f"if ({condition}) {{")
            lines += _block(ins, i, target - (other is not None), positions, depth + 1)
            if other is not None:
                lines.append(margin + "} else {")
                lines += _block(ins, target, other, positions, depth + 1)
            lines.append(margin + "}")
            i = target if other is None else other
        elif o == 0x1B:
            turns = unstack()[0]
            level, j = 1, i
            while level:
                level += {0x1B: 1, 0x1C: -1}.get(ins[j][1], 0)
                j += 1
            if ins[j - 1][0] + 2 - ins[j - 1][2] != ins[i][0]:
                raise Error("irregular loop")
            instruction(f"repeat ({turns}) {{")
            lines += _block(ins, i, j - 1, positions, depth + 1)
            lines.append(margin + "}")
            i = j
        elif o in (0x15, 0x18):
            instruction(f"{READS[arg][0]}{'++' if o == 0x15 else '--'};")
        elif o in (0x16, 0x19):
            stack.append((f"{'++' if o == 0x16 else '--'}{READS[arg][0]}", 9))
        elif o in (0x17, 0x1A):
            stack.append((f"{READS[arg][0]}{'++' if o == 0x17 else '--'}", 9))
        else:
            raise Error(f"code {o:02X} not translated")
    if stack:
        if not depth:
            raise Error("unused value")
        text = "value " + ", ".join(t for t, _ in stack) + ";"
        stack.clear()
        instruction(text)
    return lines


def disassemble(data, p=0):
    """Source lines and the position after the expression."""
    ins, end = split_code(data, p)
    try:
        lines = _block(ins, 0, len(ins), {q: i for i, (q, _, _) in enumerate(ins)}, 0)
        if assemble("\n".join(lines)) == data[p:end]:
            return lines, end
    except (Error, IndexError):
        pass
    return [f"bytes {data[p:end].hex(' ')};"], end


# --- Assembly ---

_TOKEN = re.compile(r"\s*(?:#[^\n]*\n?\s*)*(?:(\d+)|(\w+)|(\+\+|--|&&|\|\||[=!<>]=|[-+*/<>=(){},;]))")


class _Lexer:
    def __init__(self, text):
        self.text, self.tokens, p = text, [], 0
        text = text.rstrip()
        while p < len(text):
            m = _TOKEN.match(text, p)
            if not m:
                if not re.sub(r"#[^\n]*", "", text[p:]).strip():
                    break
                raise Error(f"cannot parse: {text[p:p + 30]!r}")
            self.tokens.append(m[1] or m[2] or m[3])
            p = m.end()
        self.i = 0

    def peek(self, n=0):
        return self.tokens[self.i + n] if self.i + n < len(self.tokens) else None

    def take(self, expected=None):
        j = self.peek()
        if j is None or expected is not None and j != expected:
            raise Error(f"'{expected or 'more code'}' expected, '{j}' found")
        self.i += 1
        return j


# Intermediate code: numbers, or raw bytes.

def _emit(code):
    """Bytes of a sequence of elements, grouping neighboring constants."""
    out, pending = bytearray(), []

    def flush():
        if len(pending) == 1:
            out.extend((0, pending[0]) if 0 <= pending[0] < 256 else b"\x01" + _encode_number(pending[0]))
        elif pending:
            for i in range(0, len(pending), 255):
                batch = pending[i:i + 255]
                out.extend((0x1D, len(batch)))
                for n in batch:
                    out.extend(_encode_number(n))
        pending.clear()

    for e in code:
        if isinstance(e, int):
            pending.append(e)
        else:
            flush()
            out += e
    flush()
    return bytes(out)


def _variable(name, write=False):
    if name not in NUMBER:
        raise Error(f"unknown name: {name}")
    n = NUMBER[name]
    if write and (n > 16 or 8 <= n <= 12):
        raise Error(f"{name} cannot be written")
    return n


def _call(lx, name, code):
    n = _variable(name)
    _, expected, returns = READS[n]
    given = 0
    if lx.peek() == "(":
        lx.take()
        while lx.peek() != ")":
            if given:
                lx.take(",")
            _expression(lx, 0, code)
            given += 1
        lx.take(")")
    if given != expected:
        raise Error(f"{name}: {expected} arguments expected, {given} given")
    code.append(bytes((2, n)))
    return returns


def _factor(lx, code):
    j = lx.take()
    if j == "(":
        _expression(lx, 0, code)
        lx.take(")")
    elif j == "-":
        _factor(lx, code)
        code.append(b"\x06")
    elif j in ("++", "--"):
        code.append(bytes((0x16 if j == "++" else 0x19, _variable(lx.take(), True))))
    elif j.isdigit():
        code.append(int(j))
    elif lx.peek() in ("++", "--"):
        code.append(bytes((0x17 if lx.take() == "++" else 0x1A, _variable(j, True))))
    elif not _call(lx, j, code):
        raise Error(f"{j} does not return a value")


def _expression(lx, rank, code):
    _factor(lx, code)
    while lx.peek() in CODES and CODES[lx.peek()][1] > rank:
        o, r = CODES[lx.take()]
        _expression(lx, r, code)
        code.append(bytes((o,)))


def _source_block(lx):
    lx.take("{")
    code = bytearray()
    while lx.peek() != "}":
        code += _statement(lx)
    lx.take("}")
    return bytes(code)


def _short(n):
    if n > 255:
        raise Error(f"block of {n} bytes, at most 255")
    return n


def _statement(lx):
    j, code = lx.take(), []
    if j == "if":
        lx.take("(")
        _expression(lx, 0, code)
        lx.take(")")
        body = _source_block(lx)
        if lx.peek() == "else":
            lx.take()
            other = _source_block(lx)
            body += bytes((0x12, _short(len(other))))
            return _emit(code) + bytes((0x13, _short(len(body)))) + body + other
        return _emit(code) + bytes((0x13, _short(len(body)))) + body
    if j == "repeat":
        lx.take("(")
        _expression(lx, 0, code)
        lx.take(")")
        body = _source_block(lx)
        return _emit(code) + b"\x1B" + body + bytes((0x1C, _short(len(body) + 2)))
    if j in ("return", "value"):
        while lx.peek() != ";":
            if code:
                lx.take(",")
            _expression(lx, 0, code)
        if j == "return":
            code.append(b"\x11")
    elif lx.peek() == "=":
        lx.take()
        _expression(lx, 0, code)
        code.append(bytes((3, _variable(j, True))))
    elif lx.peek() in ("++", "--"):
        code.append(bytes((0x15 if lx.take() == "++" else 0x18, _variable(j, True))))
    elif _call(lx, j, code):
        raise Error(f"value of {j} is unused")
    lx.take(";")
    return _emit(code)


def assemble(text):
    """Bytes of an expression, including the final 11."""
    if text.strip().startswith("bytes "):
        return bytes.fromhex(text.strip()[7:].rstrip("; \n"))
    lx, code, finished = _Lexer(text), bytearray(), False
    while lx.peek() is not None:
        finished = lx.peek() == "return"
        code += _statement(lx)
    return bytes(code) + (b"" if finished else b"\x11")
