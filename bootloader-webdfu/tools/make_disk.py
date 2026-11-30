#!/usr/bin/env python3
"""Собирает образ диска FAT12 со страницей прошивки (web/index.html) и записывает
его в disk_image.c в разреженном виде (во Flash хранятся только ненулевые участки).

    python3 tools/make_disk.py             - собрать disk_image.c
    python3 tools/make_disk.py disk.img    - то же и сохранить полный образ в файл

Страница кладётся на диск самораспаковывающейся: сжатые данные + загрузчик,
браузер разжимает их через DecompressionStream. Для наименьшего размера нужны
zopfli (pip install zopfli) и html-minifier-terser (npm i -g html-minifier-terser),
без них используются встроенный минификатор и стандартный zlib.
"""
import os
import re
import shutil
import subprocess
import sys
import zlib

SECTOR = 512
ROOT_ENTRIES = 16
LABEL = b"WEBDFU     "          # метка тома, 11 символов

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
ARGS = sys.argv[1:]
NAME = "webdfu"                     # режим: самораспаковывающаяся страница + разреженный образ
EXAMPLE = ROOT
WEB = os.path.join(ROOT, "web")

README = (
    "﻿Milandr K1986VE92FI - USB flash drive + WebUSB (TinyUSB).\r\n"
    "\r\n"
    "Open index.htm from this drive in Chrome or Edge,\r\n"
    "press the \"Connect board\" button and choose the board in the list.\r\n"
    "The page controls the LEDs, shows the buttons and the temperature.\r\n"
    "\r\n"
    "The page is stored in the flash memory of the microcontroller.\r\n"
    "The disk is read only.\r\n"
)



def minify_js(src):
    """Убирает комментарии, отступы, пустые строки и пробелы вокруг знаков. Переводы строк остаются,
    поэтому код работает как прежде. В исходнике нет регулярных выражений и конструкций вида "a + +b"."""
    out, strings, i, n = [], [], 0, len(src)
    while i < n:
        c = src[i]
        if c in "'\"`":                                   # строка: прячем под номером, чтобы не трогать
            j = i + 1
            while j < n and src[j] != c:
                j += 2 if src[j] == "\\" else 1
            strings.append(src[i:j + 1])
            out.append("\x00%d\x00" % (len(strings) - 1))
            i = j + 1
        elif src.startswith("//", i):                      # однострочный комментарий
            while i < n and src[i] != "\n":
                i += 1
        elif src.startswith("/*", i):                      # многострочный комментарий
            i = src.index("*/", i) + 2
        else:
            out.append(c)
            i += 1
    text = "".join(out)
    text = re.sub(r"[ \t]+", " ", text)
    text = re.sub(r" ?([=+\-*/%<>!&|?:,;{}()\[\]]) ?", r"\1", text)   # пробелы вокруг знаков
    text = re.sub(r"\n+", "\n", text.replace("\r", ""))
    text = "\n".join(ln.strip() for ln in text.split("\n")).strip("\n")
    return re.sub("\x00(\\d+)\x00", lambda m: strings[int(m.group(1))], text)


def minify_css(css):
    css = re.sub(r"/\*.*?\*/", "", css, flags=re.S)
    css = re.sub(r"\s+", " ", css)
    return re.sub(r"\s*([{};:,>])\s*", r"\1", css).replace(";}", "}").strip()


def minify_html(src):
    src = re.sub(r"<!--.*?-->", "", src, flags=re.S)
    src = re.sub(r"<style>(.*?)</style>", lambda m: "<style>" + minify_css(m.group(1)) + "</style>", src, flags=re.S)
    lines = (ln.strip() for ln in src.split("\n"))
    return "\n".join(ln for ln in lines if ln)


def minify_inline_js(src):
    """Бережное уменьшение встроенного скрипта страницы: убирает многострочные комментарии в начале строк,
    строки-комментарии, комментарии в конце строк (после двух и более пробелов), отступы и пустые строки.
    Код, строки и регулярные выражения не меняются, переводы строк остаются."""
    out, in_block = [], False
    for ln in src.split("\n"):
        t = ln.strip()
        if in_block:
            if "*/" in t:
                in_block = False
                t = t[t.index("*/") + 2:].strip()
            else:
                continue
        if t.startswith("/*"):
            if "*/" not in t:
                in_block = True
                continue
            t = t[t.index("*/") + 2:].strip()
        if t.startswith("//"):
            continue
        t = re.sub(r"\s{2,}//[^'\"`]*$", "", t)
        if t:
            out.append(t)
    return "\n".join(out)


def minify_page(src):
    """index.html загрузчика WebDFU: стили и скрипт встроены в страницу."""
    src = re.sub(r"<script>(.*?)</script>", lambda m: "<script>\n" + minify_inline_js(m.group(1)) + "\n</script>", src, flags=re.S)
    return minify_html(src)


def minify_page_best(path):
    """Лучшее уменьшение страницы: html-minifier-terser (если установлен Node.js), иначе встроенное."""
    local_cli = os.path.join(HERE, "node_modules", ".bin", "html-minifier-terser")
    cli = local_cli if os.path.isfile(local_cli) else shutil.which("html-minifier-terser")
    npx = shutil.which("npx")
    if cli or npx:
        try:
            command = [cli] if cli else [npx, "--no-install", "html-minifier-terser"]
            out = subprocess.run(command + ["--collapse-whitespace", "--remove-comments",
                                  "--minify-css", '{"level":2}', "--minify-js", '{"compress":{"passes":2},"mangle":{"toplevel":true}}',
                                  "--remove-attribute-quotes", "--remove-redundant-attributes", "--use-short-doctype", path],
                                 capture_output=True, check=True, timeout=120)
            if out.stdout:
                print("  страница уменьшена html-minifier-terser")
                return out.stdout
        except Exception:
            pass
    print("  страница уменьшена встроенным минификатором (для лучшего результата: npm i html-minifier-terser)")
    return minify_page(open(path, encoding="utf-8").read()).encode("utf-8")


def deflate_best(data):
    """Сжатие в формате zlib: zopfli (pip install zopfli) или стандартный zlib."""
    try:
        from zopfli.zopfli import compress
        print("  сжатие zopfli")
        return compress(data, numiterations=500, gzip_mode=0)
    except Exception:
        print("  сжатие zlib (для лучшего результата: pip install zopfli)")
        return zlib.compress(data, 9)


def self_unpacking_page(path):
    """Самораспаковывающаяся страница: загрузчик + сжатая страница. Сжатые байты хранятся в строке
    скрипта как есть (кодировка страницы windows-1252), браузер разжимает их через DecompressionStream
    и выводит исходную страницу. Так страница занимает примерно в 3 раза меньше места во Flash."""
    page = minify_page_best(path)
    # CP1251 нужна для сжатия. В браузере TextDecoder восстанавливает Unicode.
    codec = 'utf-8'
    try:
        page = page.decode('utf-8').encode('cp1251')
        codec = 'cp1251'  # Standard TextDecoder alias for Windows-1251.
    except UnicodeEncodeError:
        pass
    z = deflate_best(page)
    # Экранируем в строке скрипта только то, что нужно: кавычку, обратную косую черту, переводы строк,
    # нулевой байт и "<" перед "/" или "!" (иначе парсер HTML может принять это за </script> или <!--)
    esc = bytearray()
    for i, b in enumerate(z):
        nxt = z[i + 1] if i + 1 < len(z) else 0
        if b in (0x27, 0x5C):
            esc += b"\\" + bytes([b])
        elif b == 0x0A:
            esc += b"\\n"
        elif b == 0x0D:
            esc += b"\\r"
        elif b == 0x00:
            esc += b"\\x00" if 0x30 <= nxt <= 0x39 else b"\\0"
        elif b == 0x3C and nxt in (0x2F, 0x21):
            esc += b"\\x3c"
        else:
            esc.append(b)
    # Для TextDecoder имя latin1 означает Windows-1252. Учитываем байты 0x80–0x9F
    # в обратной таблице. Браузер распаковывает поток в формате deflate.
    head = b"<meta charset=latin1><script>{const s='"
    tail = ("',m=new TextDecoder('latin1').decode(new Uint8Array(256).map((_,i)=>i));"
            "if(window.DecompressionStream)new Response(new Response(Uint8Array.from(s,c=>m.indexOf(c))).body"
            ".pipeThrough(new DecompressionStream('deflate'))).arrayBuffer().then(b=>{document.open().write(new TextDecoder('"+codec+"').decode(b));document.close()});"
            "else document.write('Browser unsupported')}</script>").encode("ascii")
    print("  страница %d байт, сжатая %d байт, index.htm %d байт" % (len(page), len(z), len(head) + len(esc) + len(tail)))
    return head + bytes(esc) + tail


def read(name):
    return open(os.path.join(WEB, name), encoding="utf-8").read()


# Уменьшаем копии файлов для образа, чтобы он поместился во Flash.
# (имя 8.3, содержимое)
README_WEBDFU = "Открыть index.htm."

if NAME == "webdfu":
    FILES = [
        ("INDEX   HTM", self_unpacking_page(os.path.join(WEB, "index.html"))),
        ("README  TXT", README_WEBDFU.encode("utf-8")),
    ]
else:
    FILES = [
        ("INDEX   HTM", minify_html(read("index.html")).encode("utf-8")),
        ("APP     JS ", minify_js(read("app.js")).encode("utf-8")),
        ("README  TXT", README.encode("utf-8")),
    ]


def build():
    clusters_per_file = [max(1, -(-len(data) // SECTOR)) for _, data in FILES]
    data_clusters = sum(clusters_per_file)
    total_clusters = data_clusters + 2                       # +2 служебных элемента FAT
    if total_clusters >= 4085:
        sys.exit("слишком большой образ для FAT12")
    fat_sectors = -(-(total_clusters * 3 // 2 + 1) // SECTOR)
    root_sectors = ROOT_ENTRIES * 32 // SECTOR
    first_data = 1 + fat_sectors + root_sectors
    total = max(first_data + data_clusters, 16)              # меньше 8 КБ Windows не монтирует

    img = bytearray(total * SECTOR)

    # загрузочный сектор
    boot = bytearray([0xEB, 0x3C, 0x90]) + b"MSDOS5.0"
    boot += (SECTOR).to_bytes(2, "little") + bytes([1])      # байт в секторе, секторов в кластере
    boot += (1).to_bytes(2, "little") + bytes([1])           # зарезервировано, копий FAT
    boot += ROOT_ENTRIES.to_bytes(2, "little") + total.to_bytes(2, "little")
    boot += bytes([0xF8]) + fat_sectors.to_bytes(2, "little")
    boot += (1).to_bytes(2, "little") + (1).to_bytes(2, "little") + bytes(4) + bytes(4)
    boot += bytes([0x80, 0x00, 0x29]) + bytes([0x34, 0x12, 0x00, 0x00]) + LABEL + b"FAT12   "
    assert len(boot) == 62
    img[0:62] = boot
    img[510:512] = b"\x55\xAA"

    # FAT12: цепочки кластеров
    fat = [0xFF8, 0xFFF] + [0] * data_clusters
    root = bytearray(ROOT_ENTRIES * 32)
    root[0:11] = LABEL
    root[11] = 0x08                                          # запись-метка тома
    cluster = 2
    for i, ((name, data), n) in enumerate(zip(FILES, clusters_per_file)):
        for k in range(n):
            fat[cluster + k] = cluster + k + 1 if k < n - 1 else 0xFFF
        off = (first_data + cluster - 2) * SECTOR
        img[off:off + len(data)] = data
        e = root[(i + 1) * 32:(i + 2) * 32]
        e[0:11] = name.encode("ascii")
        e[11] = 0x21                                         # только чтение + архивный
        e[12] = 0x18                                         # имя и расширение строчными
        e[24:26] = (0x5A21).to_bytes(2, "little")            # дата 01.01.2025
        e[22:24] = (0).to_bytes(2, "little")
        e[26:28] = cluster.to_bytes(2, "little")
        e[28:32] = len(data).to_bytes(4, "little")
        root[(i + 1) * 32:(i + 2) * 32] = e
        cluster += n

    fat_bytes = bytearray(fat_sectors * SECTOR)
    for i, v in enumerate(fat):
        p = i * 3 // 2
        if i % 2 == 0:
            fat_bytes[p] = v & 0xFF
            fat_bytes[p + 1] = (fat_bytes[p + 1] & 0xF0) | (v >> 8)
        else:
            fat_bytes[p] = (fat_bytes[p] & 0x0F) | ((v & 0x0F) << 4)
            fat_bytes[p + 1] = v >> 4
    img[SECTOR:SECTOR + len(fat_bytes)] = fat_bytes
    r = (1 + fat_sectors) * SECTOR
    img[r:r + len(root)] = root
    return bytes(img), total


def write_sparse(img, total, out):
    """Разреженный образ: во Flash хранятся только ненулевые участки диска (загрузочный сектор, FAT,
    корневой каталог, файлы). Нули между ними msc_disk.c отдаёт сам. Экономит около 1,5 КБ Flash."""
    runs, i, n = [], 0, len(img)
    while i < n:
        if img[i] == 0:
            i += 1
            continue
        j, zeros = i, 0
        while j < n and zeros < 32:
            zeros = zeros + 1 if img[j] == 0 else 0
            j += 1
        end = j - zeros
        runs.append((i, img[i:end]))
        i = end
    stored = sum(len(d) for _, d in runs)
    with open(out, "w", newline="\n", encoding="utf-8") as f:
        f.write("// Файл создан tools/make_disk.py из каталога web/. Не правьте вручную.\n")
        f.write("// Разреженный образ диска FAT12: %d секторов по 512 байт (%d байт), во Flash хранится %d байт.\n" % (total, len(img), stored))
        f.write("// Нули между участками msc_disk.c отдаёт сам.\n\n")
        f.write("#include <stdint.h>\n\n#include \"disk_image.h\"\n\n")
        f.write("const uint32_t disk_image_blocks = %d;\n\n" % total)
        for k, (off, data) in enumerate(runs):
            f.write("static const uint8_t extent%d[%d] = {\n" % (k, len(data)))
            for p in range(0, len(data), 16):
                f.write("  " + ", ".join("0x%02X" % b for b in data[p:p + 16]) + ",\n")
            f.write("};\n\n")
        f.write("const disk_extent_t disk_extents[%d] = {\n" % len(runs))
        for k, (off, data) in enumerate(runs):
            f.write("  {0x%05X, %5d, extent%d},\n" % (off, len(data), k))
        f.write("};\n\nconst uint32_t disk_extent_count = %d;\n" % len(runs))
    return stored


def main():
    img, total = build()
    out = os.path.join(EXAMPLE, "disk_image.c")
    if NAME == "webdfu":
        stored = write_sparse(img, total, out)
        if ARGS:
            open(ARGS[0], "wb").write(img)
        for name, data in FILES:
            print("  %s %d байт" % (name.strip(), len(data)))
        print("disk_image.c: диск %d секторов, во Flash %d байт" % (total, stored))
        return
    lines = []
    for i in range(0, len(img), 16):
        lines.append("  " + ", ".join("0x%02X" % b for b in img[i:i + 16]) + ",")
    with open(out, "w", newline="\n") as f:
        f.write("// Файл создан tools/make_disk.py из каталога web/. Не правьте вручную.\n")
        f.write("// Образ диска FAT12 (%d секторов по 512 байт, %d байт) лежит во флеш-памяти.\n\n" % (total, len(img)))
        f.write("#include <stdint.h>\n\n")
        f.write("const uint32_t disk_image_blocks = %d;\n\n" % total)
        f.write("const uint8_t disk_image[%d] = {\n" % len(img))
        f.write("\n".join(lines) + "\n};\n")
    if ARGS:                                                 # python make_disk.py [пример] file.img - сохранить и образ
        open(ARGS[0], "wb").write(img)
    for name, data in FILES:
        print("  %s %d байт" % (name.strip(), len(data)))
    print("usb/disk_image.c: %d секторов, %d байт" % (NAME, total, len(img)))


if __name__ == "__main__":
    main()
