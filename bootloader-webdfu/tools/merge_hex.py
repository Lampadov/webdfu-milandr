#!/usr/bin/env python3
"""Один hex для программатора: загрузчик WebDFU + программа пользователя, как будто программа
уже записана через WebDFU.

    python3 tools/merge_hex.py K1986VE92_WebDFU.hex MiniFI_Demo.hex plata.hex

Из hex загрузчика берётся всё, кроме заглушки по 0x08000000. В таблице векторов программы
слово 1 заменяется входом загрузчика (из заглушки), исходный Reset_Handler кладётся в слово 7 -
резервные слова 8/9 содержат CRC и длину, как после DFU. После прошивки plata.hex программатором (Erase Full Chip
или Erase Sectors) плата сразу запускает программу, а двойной RESET переводит её в WebDFU.
"""
import sys
import zlib
from pathlib import Path

BASE, LOADER = 0x08000000, 0x0801C000

FLASH_END = 0x08020000
STUB_END = BASE + 32


def read_hex(path):
    mem, upper, eof = {}, 0, False
    for n, line in enumerate(Path(path).read_text(encoding="ascii").splitlines(), 1):
        line = line.strip()
        if not line:
            continue
        def bad():
            raise ValueError("%s:%d: неверная запись Intel HEX" % (path, n))
        if eof or not line.startswith(":"):
            bad()
        try:
            b = bytes.fromhex(line[1:])
        except ValueError:
            bad()
        if len(b) < 5 or len(b) != b[0] + 5 or sum(b) & 255:
            bad()
        cnt, addr, typ, data = b[0], int.from_bytes(b[1:3], "big"), b[3], b[4:-1]
        if typ == 0:
            if addr + cnt > 65536 or upper + addr + cnt > 0x100000000:
                bad()
            for i, v in enumerate(data):
                a = upper + addr + i
                if a in mem and mem[a] != v:
                    bad()
                mem[a] = v
        elif typ == 1:
            if cnt or addr:
                bad()
            eof = True
        elif typ in (2, 4):
            if cnt != 2 or addr:
                bad()
            upper = int.from_bytes(data, "big") << (4 if typ == 2 else 16)
        elif typ in (3, 5):
            if cnt != 4 or addr:
                bad()
        else:
            bad()
    if not eof:
        raise ValueError("%s: нет конца файла Intel HEX" % path)
    return mem


def word(mem, a):
    return sum(mem.get(a + i, 0xFF) << (8 * i) for i in range(4))


def put(mem, a, v):
    for i in range(4):
        mem[a + i] = (v >> (8 * i)) & 0xFF


def write_hex(mem, path):
    out, upper = [], None
    addrs = sorted(mem)
    i = 0
    while i < len(addrs):
        a = addrs[i]
        row = [mem[a]]
        while len(row) < 16 and i + len(row) < len(addrs) and addrs[i + len(row)] == a + len(row) \
                and (a + len(row)) & 0xFFFF:
            row.append(mem[a + len(row)])
        if a >> 16 != upper:
            upper = a >> 16
            rec = bytes([2, 0, 0, 4, upper >> 8, upper & 0xFF])
            out.append(":" + (rec + bytes([-sum(rec) & 0xFF])).hex().upper())
        rec = bytes([len(row), (a >> 8) & 0xFF, a & 0xFF, 0]) + bytes(row)
        out.append(":" + (rec + bytes([-sum(rec) & 0xFF])).hex().upper())
        i += len(row)
    out.append(":00000001FF")
    Path(path).write_text("\n".join(out) + "\n", encoding="ascii")


def main():
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    try:
        loader, app = read_hex(sys.argv[1]), read_hex(sys.argv[2])
    except (ValueError, OSError) as error:
        sys.exit(str(error))

    # Reset_Handler у обоих загрузчиков может быть в последних 8 КиБ Flash.
    # Проверяем весь диапазон загрузчика, затем убираем стартовую таблицу.
    if LOADER not in loader or any(
        not (BASE <= address < STUB_END or LOADER <= address < FLASH_END)
        for address in loader
    ):
        sys.exit(f"Неверная карта HEX загрузчика: ожидаются заглушка по 0x{BASE:08X} "
                 f"и область загрузчика с 0x{LOADER:08X} до 0x{FLASH_END - 1:08X}")

    sp, entry = word(loader, BASE), word(loader, BASE + 4)
    reset = entry & ~1
    if (any(address not in loader for address in range(BASE, BASE + 8)) or
            not 0x20000100 <= sp <= 0x20008000 or sp & 7 or
            not (entry & 1) or not LOADER <= reset < FLASH_END - 1):
        sys.exit(f"Неверные векторы заглушки в HEX загрузчика: стек 0x{sp:08X}, вход 0x{entry:08X}")
    if reset not in loader or reset + 1 not in loader or loader[reset] == loader[reset + 1] == 0xFF:
        sys.exit(f"В HEX загрузчика нет кода по адресу входа 0x{reset:08X}")

    if not app or min(app) != BASE:
        sys.exit("программа должна начинаться с 0x08000000")
    if max(app) >= LOADER:
        sys.exit("программа больше 112 КБ: заходит на загрузчик 0x%08X" % LOADER)
    length = max(app) - BASE + 1
    sp, rst = word(app, BASE), word(app, BASE + 4)
    if length < 40 or sp & 7 or not 0x20000100 <= sp <= 0x20008000 or not (rst & 1) or not BASE + 40 <= rst & ~1 <= BASE + length - 2:
        sys.exit("в начале программы нет таблицы векторов (стек 0x%08X, сброс 0x%08X)" % (sp, rst))
    if word(app, BASE + 28) not in (0, 0xFFFFFFFF):
        sys.exit("слово 7 таблицы векторов программы не пустое: файл уже с подменённым вектором?")

    old_size, old_crc = word(app, BASE + 36), word(app, BASE + 32)
    if old_size in (0, 0xFFFFFFFF):
        if old_crc not in (0, 0xFFFFFFFF):
            sys.exit("резервное слово 8 занято")
    elif not 40 <= old_size <= LOADER - BASE:
        sys.exit("резервное слово 9 занято")
    mem = {a: v for a, v in loader.items() if a >= LOADER}
    mem.update(app)
    put(mem, BASE + 4, entry)
    for index in (7, 8, 9):
        put(mem, BASE + 4*index, 0xFFFFFFFF)
    staged = bytes(mem.get(BASE+i, 255) for i in range(length))
    crc = zlib.crc32(rst.to_bytes(4, "little"), zlib.crc32(staged)) ^ 0xFFFFFFFF
    put(mem, BASE + 28, rst)
    put(mem, BASE + 36, length)
    put(mem, BASE + 32, crc)
    write_hex(mem, sys.argv[3])
    print("загрузчик: вход 0x%08X, программа: стек 0x%08X, сброс 0x%08X, %d байт" % (entry, sp, rst, len(app)))
    print("записано: %s" % sys.argv[3])


if __name__ == "__main__":
    main()
