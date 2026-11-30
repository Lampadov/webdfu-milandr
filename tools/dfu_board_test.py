#!/usr/bin/env python3
"""Generate runnable fixtures and test a DFU board with dfu-util."""

import argparse
from datetime import datetime
import hashlib
from pathlib import Path
import re
import struct
import subprocess
import sys

PAGE = 4096
FLASH_BASE = 0x08000000
PROFILES = {
    "dfu": ("cafe:7778", 0, 120 * 1024),
    "webdfu": ("cafe:7777", 1, 112 * 1024),
}
DEFAULT_SEED = Path(__file__).resolve().parent / "fixtures" / "HelloW.bin"
DFU_LINE = re.compile(r'^Found DFU: \[([0-9a-f]{4}:[0-9a-f]{4})\]\s*(.*)$', re.I)
FIELD = re.compile(r'(\w+)=(?:"([^"]*)"|([^,\s]+))')


class TestError(Exception):
    """A failed host check or a firmware transfer."""


def validate_seed(image):
    if len(image) < 42:
        raise TestError("Исходный BIN слишком короткий для таблицы векторов и кода входа.")
    sp, entry = struct.unpack_from("<II", image)
    if not 0x20000100 <= sp <= 0x20008000 or sp & 7:
        raise TestError(f"Неверный MSP исходного BIN: 0x{sp:08X}.")
    if not entry & 1 or not FLASH_BASE + 40 <= (entry & ~1) <= FLASH_BASE + len(image) - 2:
        raise TestError(f"Неверный Reset_Handler исходного BIN: 0x{entry:08X}.")
    if any(image[28:40]):
        raise TestError("Слова 7–9 исходного BIN должны быть нулевыми для побайтной проверки UPLOAD.")


def make_images(seed, maximum, output, oversize):
    validate_seed(seed)
    if len(seed) > PAGE - 1:
        raise TestError(f"Для всех граничных тестов нужен исходный BIN не длиннее {PAGE - 1} байт.")
    # Дописываем к готовому образу повторяемый шаблон из байтов, отличных от 0xFF.
    pattern = bytes(range(255))
    padding = pattern * ((maximum + 1 - len(seed) + len(pattern) - 1) // len(pattern))
    lengths = dict.fromkeys((len(seed), PAGE - 1, PAGE, PAGE + 1, 8192, 9800, maximum - 1, maximum))
    if oversize:
        lengths[maximum + 1] = None
    images = {}
    for length in lengths:
        path = output / f"HelloW-{length}.bin"
        path.write_bytes(seed + padding[:length - len(seed)])
        images[length] = path
    return images


def dfu_interfaces(listing, usb_id):
    interfaces = []
    for line in listing.splitlines():
        match = DFU_LINE.match(line.strip())
        if match and match[1].lower() == usb_id:
            interfaces.append({key: quoted if value == "" else value
                               for key, quoted, value in FIELD.findall(match[2])})
    return interfaces


class Board:
    def __init__(self, tool, usb_id, interface, log):
        self.tool = tool
        self.usb_id = usb_id
        self.interface = interface
        self.log = log
        self.port = None

    def run(self, arguments):
        command = [self.tool, *map(str, arguments)]
        print(subprocess.list2cmdline(command), file=self.log, flush=True)
        try:
            result = subprocess.run(command, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                                    stderr=subprocess.STDOUT, encoding="utf-8", errors="replace",
                                    timeout=120, check=False)
        except subprocess.TimeoutExpired as error:
            if error.output:
                print(error.output.decode("utf-8", errors="replace"), file=self.log, flush=True)
            raise TestError("dfu-util не завершился за 120 секунд.") from error
        print(result.stdout, file=self.log, flush=True)
        return result

    def locate(self):
        listing = self.run(["-l"])
        interfaces = dfu_interfaces(listing.stdout, self.usb_id)
        if listing.returncode or not interfaces:
            raise TestError(f"DFU-устройство {self.usb_id} не найдено. Проверьте режим DFU и драйвер.")
        if len(interfaces) != 1:
            raise TestError(f"Для {self.usb_id} найдено несколько DFU-интерфейсов. Оставьте одну плату.")
        info = interfaces[0]
        if info.get("intf") != str(self.interface) or info.get("alt") != "0":
            raise TestError(f"Ожидается DFU-интерфейс {self.interface}, alt 0: {info}.")
        return info

    def transfer(self, arguments):
        current_port = self.locate().get("path")
        if not self.port or current_port != self.port:
            raise TestError("Исходный USB-порт недоступен. Подключите ту же плату к прежнему порту.")
        return self.run(["-d", self.usb_id, "-p", self.port, "-a", 0, "-t", PAGE, *arguments])


def compare(image, readback):
    expected = image.read_bytes()
    actual = readback.read_bytes()
    if actual != expected:
        offset = next((i for i, (a, b) in enumerate(zip(expected, actual)) if a != b),
                      min(len(expected), len(actual)))
        raise TestError(f"Чтение не совпало: ожидалось {len(expected)}, получено {len(actual)} байт. "
                        f"Первое различие на смещении 0x{offset:X}.")
    return hashlib.sha256(actual).hexdigest()


def check_image(board, image, output, manual_reentry):
    print(f"Запись и чтение {image.stat().st_size} байт", flush=True)
    result = board.transfer(["-D", image])
    if result.returncode:
        raise TestError(f"dfu-util отклонил {image.name}.")
    if manual_reentry:
        input("Верните плату в DFU на том же USB-порту и нажмите Enter: ")
    readback = output / f"{image.stem}-readback.bin"
    try:
        result = board.transfer(["-U", readback])
    except TestError as error:
        if not manual_reentry:
            raise TestError(f"{error} Для автозапуска приложения используйте --manual-reentry.") from error
        raise
    if result.returncode or not readback.is_file():
        raise TestError(f"Не удалось считать {image.name}.")
    digest = compare(image, readback)
    print(f"  OK  SHA-256 {digest}")
    print(f"OK {image.name} SHA-256 {digest}", file=board.log, flush=True)


def parse_args():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("profile", choices=PROFILES)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--write", action="store_true", help="заменить приложение на тестовые образы")
    mode.add_argument("--images-only", action="store_true", help="создать образы без платы")
    parser.add_argument("--manual-reentry", action="store_true", help="входить в DFU вручную после записи")
    parser.add_argument("--oversize", action="store_true", help="добавить тест с превышением на один байт")
    parser.add_argument("--seed", type=Path, default=DEFAULT_SEED, help="исходный BIN вместо штатного HelloW")
    parser.add_argument("--dfu-util", default="dfu-util", help="имя или путь к dfu-util")
    parser.add_argument("--out", type=Path, help="новый каталог для образов, чтения и журнала")
    args = parser.parse_args()
    if args.manual_reentry and not args.write:
        parser.error("--manual-reentry требует --write")
    if args.oversize and not (args.write or args.images_only):
        parser.error("--oversize требует --write или --images-only")
    return args


def main():
    args = parse_args()
    usb_id, interface, maximum = PROFILES[args.profile]
    stamp = datetime.now().strftime("%Y%m%d-%H%M%S-%f")
    output = (args.out or Path("dist") / "dfu-board-tests" / f"{args.profile}-{stamp}").resolve()
    try:
        output.mkdir(parents=True, exist_ok=False)
        if args.write or args.images_only:
            seed = args.seed.read_bytes()
            images = make_images(seed, maximum, output, args.oversize)
            print("Образы (байт):", ", ".join(map(str, images)))
        if args.images_only:
            print(f"Результаты: {output}")
            return 0

        with (output / "test.log").open("w", encoding="utf-8") as log:
            board = Board(args.dfu_util, usb_id, interface, log)
            info = board.locate()
            board.port = info.get("path")
            print(f"DFU найден: {usb_id}, интерфейс {interface}, alt 0, порт {board.port or 'не сообщён'}")
            if args.write:
                if not board.port:
                    raise TestError("dfu-util не показал USB-путь. Запись без привязки к порту недоступна.")
                for length, image in images.items():
                    if length <= maximum:
                        check_image(board, image, output, args.manual_reentry)
                if args.oversize:
                    print(f"Проверка отказа для {maximum + 1} байт", flush=True)
                    rejected = board.transfer(["-D", images[maximum + 1]])
                    if rejected.returncode == 0:
                        raise TestError("dfu-util сообщил об успехе для файла за пределами области приложения.")
                    print("  Получен отказ. Проверяю восстановление записью исходного образа.")
                print("Возвращаю исходный образ.", flush=True)
                (output / "restore").mkdir()
                check_image(board, images[len(seed)], output / "restore", args.manual_reentry)
        print(f"Проверка пройдена. Результаты: {output}")
        return 0
    except (TestError, OSError, EOFError) as error:
        print(f"Ошибка: {error}\nРезультаты: {output}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
