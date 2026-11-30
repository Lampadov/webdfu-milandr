#!/usr/bin/env python3
"""Циклы USB-энумерации загрузчика в Windows. Запуск от администратора."""

import argparse
import ctypes
import math
import re
import sys
import time
import uuid
from ctypes import wintypes
from pathlib import Path

TIMEOUT = 10.0
PROJECTS = {"dfu": "bootloader-dfu", "webdfu": "bootloader-webdfu"}


def usb_profile(profile):
    """Параметры USB выбранного загрузчика."""
    project = Path(__file__).resolve().parents[1] / PROJECTS[profile]

    def read_define(filename, name):
        source = (project / filename).read_text(encoding="utf-8")
        match = re.search(rf"^\s*#define\s+{name}\s+(0[xX][0-9a-fA-F]+|[0-9]+)\b",
                          source, re.MULTILINE)
        if not match:
            raise ValueError(f"В {filename} не найдено числовое определение {name}")
        return int(match[1], 0)

    vid = read_define("boot_config.h", "BOOT_USB_VID")
    pid = read_define("boot_config.h", "BOOT_USB_PID")
    msc = read_define("tusb_config.h", "CFG_TUD_MSC")
    return vid, pid, 2 if msc else 0, "WEBDFU" if msc else None


class GUID(ctypes.Structure):
    _fields_ = [("a", wintypes.DWORD), ("b", wintypes.WORD), ("c", wintypes.WORD), ("d", ctypes.c_ubyte * 8)]


class DEVINFO(ctypes.Structure):
    _fields_ = [("cbSize", wintypes.DWORD), ("guid", GUID), ("DevInst", wintypes.DWORD), ("res", ctypes.c_void_p)]


def init_windows_api():
    global setupapi, cfgmgr, kernel
    setupapi = ctypes.WinDLL("setupapi", use_last_error=True)
    cfgmgr = ctypes.WinDLL("cfgmgr32")
    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    setupapi.SetupDiGetClassDevsW.restype = ctypes.c_void_p
    setupapi.SetupDiGetClassDevsW.argtypes = [ctypes.c_void_p, wintypes.LPCWSTR, ctypes.c_void_p, wintypes.DWORD]
    setupapi.SetupDiEnumDeviceInfo.argtypes = [ctypes.c_void_p, wintypes.DWORD, ctypes.POINTER(DEVINFO)]
    setupapi.SetupDiGetDeviceInstanceIdW.argtypes = [ctypes.c_void_p, ctypes.POINTER(DEVINFO), wintypes.LPWSTR,
                                                     wintypes.DWORD, ctypes.POINTER(wintypes.DWORD)]
    setupapi.SetupDiDestroyDeviceInfoList.argtypes = [ctypes.c_void_p]
    cfgmgr.CM_Get_DevNode_Status.argtypes = [ctypes.POINTER(wintypes.ULONG), ctypes.POINTER(wintypes.ULONG),
                                             wintypes.DWORD, wintypes.ULONG]
    kernel.CreateFileW.restype = ctypes.c_void_p
    kernel.CreateFileW.argtypes = [wintypes.LPCWSTR, wintypes.DWORD, wintypes.DWORD, ctypes.c_void_p,
                                   wintypes.DWORD, wintypes.DWORD, ctypes.c_void_p]
    kernel.DeviceIoControl.argtypes = [ctypes.c_void_p, wintypes.DWORD, ctypes.c_void_p, wintypes.DWORD,
                                       ctypes.c_void_p, wintypes.DWORD, ctypes.POINTER(wintypes.DWORD), ctypes.c_void_p]
    kernel.CloseHandle.argtypes = [ctypes.c_void_p]
    kernel.GetVolumeInformationW.argtypes = [wintypes.LPCWSTR, wintypes.LPWSTR, wintypes.DWORD, ctypes.c_void_p,
                                             ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p, wintypes.DWORD]


def usb_nodes():
    """Все присутствующие USB-устройства: список (идентификатор, devinst, исправен)."""
    h = setupapi.SetupDiGetClassDevsW(None, "USB", None, 0x2 | 0x4)       # PRESENT | ALLCLASSES
    if h in (None, ctypes.c_void_p(-1).value):
        sys.exit("Не удалось получить список USB-устройств (ошибка %d)" % ctypes.get_last_error())
    result, i = [], 0
    try:
        while True:
            d = DEVINFO()
            d.cbSize = ctypes.sizeof(DEVINFO)
            if not setupapi.SetupDiEnumDeviceInfo(h, i, ctypes.byref(d)):
                break
            i += 1
            buf = ctypes.create_unicode_buffer(512)
            need = wintypes.DWORD()
            if not setupapi.SetupDiGetDeviceInstanceIdW(h, ctypes.byref(d), buf, 512, ctypes.byref(need)):
                continue
            status, problem = wintypes.ULONG(), wintypes.ULONG()
            if cfgmgr.CM_Get_DevNode_Status(ctypes.byref(status), ctypes.byref(problem), d.DevInst, 0) != 0:
                continue
            ok = problem.value == 0 and bool(status.value & 0x8)         # без ошибки и запущен (DN_STARTED)
            result.append((buf.value.upper(), d.DevInst, ok))
    finally:
        setupapi.SetupDiDestroyDeviceInfoList(h)
    return result


disk_reference = {}                 # файлы, прочитанные при первом подключении


def read_disk(label):
    """Читает файлы смонтированного тома WEBDFU.
    Возвращает (данные, "") или (None, причина)."""
    mask = kernel.GetLogicalDrives()
    for i in range(26):
        if not mask & (1 << i):
            continue
        root = "%s:\\" % chr(65 + i)
        name = ctypes.create_unicode_buffer(261)
        if kernel.GetVolumeInformationW(root, name, 261, None, None, None, None, 0) and name.value == label:
            try:
                files = tuple((Path(root) / filename).read_bytes()
                              for filename in ("INDEX.HTM", "README.TXT"))
            except OSError as error:
                return None, f"диск {root[:2]}: ошибка чтения файлов ({error})"
            if not all(files):
                return None, "на диске WEBDFU пустой файл"
            return files, ""
    return None, "диск '%s' не смонтирован" % label


def board_state(prefix, children, label=None):
    """-> (готова, описание): устройство и все его интерфейсы найдены и исправны, диск (если есть) читается."""
    mine = [n for n in usb_nodes() if n[0].startswith(prefix)]
    if not mine:
        return False, "устройства нет на шине"
    if sum("&MI_" not in node[0] for node in mine) != 1:
        return False, "найдено несколько плат с одинаковыми VID/PID"
    bad = [n[0] for n in mine if not n[2]]
    if bad:
        return False, "ошибка у " + ", ".join(bad)
    kids = [n for n in mine if "&MI_" in n[0]]
    if len(kids) < children:
        return False, "поднялось интерфейсов %d из %d" % (len(kids), children)
    if label:
        data, why = read_disk(label)
        if data is None:
            return False, why
        if "data" not in disk_reference:
            disk_reference["data"] = data
        elif data != disk_reference["data"]:
            return False, "данные диска отличаются от первого чтения"
    return True, ""


class DEVPROPKEY(ctypes.Structure):
    _fields_ = [("fmtid", ctypes.c_ubyte * 16), ("pid", wintypes.ULONG)]


# DEVPKEY_Device_LastArrivalDate: время последнего подключения устройства (FILETIME), Windows 8 и новее
LAST_ARRIVAL = DEVPROPKEY((ctypes.c_ubyte * 16).from_buffer_copy(
    uuid.UUID("83DA6326-97A6-4088-9453-A1923F573B29").bytes_le), 102)


def arrival(prefix):
    """Время последнего подключения платы (число) или None, если узла нет или Windows его не сообщает."""
    dev = next((n for n in usb_nodes() if n[0].startswith(prefix) and "&MI_" not in n[0]), None)
    if dev is None:
        return None
    ptype, value, size = wintypes.ULONG(), ctypes.c_ulonglong(), wintypes.ULONG(8)
    if cfgmgr.CM_Get_DevNode_PropertyW(dev[1], ctypes.byref(LAST_ARRIVAL), ctypes.byref(ptype),
                                       ctypes.byref(value), ctypes.byref(size), 0) != 0:
        return None
    return value.value


def find_port(prefix):
    """Путь к хабу и номер порта, к которому подключена плата."""
    dev = next((n for n in usb_nodes() if n[0].startswith(prefix) and "&MI_" not in n[0]), None)
    if dev is None:
        sys.exit("Плата не найдена на шине: подключите её и проверьте VID/PID")
    port, rtype, size = wintypes.DWORD(), wintypes.ULONG(), wintypes.ULONG(4)
    if cfgmgr.CM_Get_DevNode_Registry_PropertyW(dev[1], 0x1D, ctypes.byref(rtype), ctypes.byref(port),
                                                ctypes.byref(size), 0) != 0:      # CM_DRP_ADDRESS
        sys.exit("Не удалось узнать номер порта")
    parent = wintypes.DWORD()
    if cfgmgr.CM_Get_Parent(ctypes.byref(parent), dev[1], 0) != 0:
        sys.exit("Не удалось найти хаб")
    hub_id = ctypes.create_unicode_buffer(512)
    cfgmgr.CM_Get_Device_IDW(parent, hub_id, 512, 0)
    guid = (ctypes.c_ubyte * 16).from_buffer_copy(uuid.UUID("F18A0E88-C30C-11D0-8815-00A0C906BED8").bytes_le)
    length = wintypes.ULONG()
    if cfgmgr.CM_Get_Device_Interface_List_SizeW(ctypes.byref(length), ctypes.byref(guid), hub_id, 0) != 0 or length.value < 2:
        sys.exit("У хаба нет интерфейса управления")
    path = ctypes.create_unicode_buffer(length.value)
    if cfgmgr.CM_Get_Device_Interface_ListW(ctypes.byref(guid), hub_id, path, length.value, 0) != 0:
        sys.exit("Не удалось получить путь к хабу")
    print("Хаб %s, порт %d" % (hub_id.value, port.value))
    return path.value, port.value


def cycle_port(hub, port):
    """Выключает и включает порт (IOCTL_USB_HUB_CYCLE_PORT). True, если хаб принял команду."""
    h = kernel.CreateFileW(hub, 0x40000000, 2, None, 3, 0, None)   # GENERIC_WRITE, SHARE_WRITE, OPEN_EXISTING
    if h in (None, ctypes.c_void_p(-1).value):
        sys.exit("Не удалось открыть хаб: запустите от имени администратора (ошибка %d)" % ctypes.get_last_error())
    try:
        params = (wintypes.ULONG * 2)(port, 0)
        got = wintypes.DWORD()
        return bool(kernel.DeviceIoControl(h, 0x00220444, params, 8, params, 8, ctypes.byref(got), None))
    finally:
        kernel.CloseHandle(h)


def wait(cond, timeout):
    """Ждёт, пока cond() вернёт истину. Возвращает затраченное время или None."""
    t0 = time.perf_counter()
    while time.perf_counter() - t0 < timeout:
        if cond():
            return time.perf_counter() - t0
        time.sleep(0.01)
    return None

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("profile", choices=PROJECTS, help="установленный на плате загрузчик")
    parser.add_argument("cycles", type=int, nargs="?", default=100, help="число циклов (по умолчанию 100)")
    parser.add_argument("pause", type=float, nargs="?", default=0.5, help="пауза между циклами, в секундах")
    args = parser.parse_args()
    if args.cycles < 1 or not math.isfinite(args.pause) or args.pause < 0:
        parser.error("число циклов должно быть положительным, пауза - неотрицательной")
    if sys.platform != "win32":
        parser.exit(1, "Для перезапуска USB-порта требуется Windows.\n")

    try:
        vid, pid, children, label = usb_profile(args.profile)
    except (OSError, ValueError) as error:
        parser.exit(1, f"Не удалось прочитать конфигурацию загрузчика: {error}\n")
    init_windows_api()
    disk_reference.clear()
    prefix = "USB\\VID_%04X&PID_%04X" % (vid, pid)
    print(f"Проверка USB {vid:04X}:{pid:04X}, циклов: {args.cycles}")

    if wait(lambda: board_state(prefix, children, label)[0], 15) is None:
        sys.exit("Плата не готова перед началом теста: " + board_state(prefix, children, label)[1])
    hub, port = find_port(prefix)

    times, fails = [], 0
    for n in range(1, args.cycles + 1):
        t0 = time.perf_counter()
        before = arrival(prefix)
        # хаб может отказать, пока плата ещё подключается после прошлого цикла: повторяем до 3 с
        if wait(lambda: cycle_port(hub, port), 3) is None:
            print("%4d: ОШИБКА, хаб не принял команду" % n)
            fails += 1
            continue
        # Отключение видно либо по пропаже узлов, либо по новому времени подключения: если плата
        # успела отключиться и вернуться между двумя опросами, узлы мы не застанем, а время изменится
        def reconnected():
            if not any(x[2] for x in usb_nodes() if x[0].startswith(prefix)):
                return True
            now = arrival(prefix)
            return before is not None and now is not None and now != before

        if wait(reconnected, 5) is None:
            print("%4d: ОШИБКА, плата не отключилась" % n)
            fails += 1
            continue
        if wait(lambda: board_state(prefix, children, label)[0], TIMEOUT) is None:
            print("%4d: ОШИБКА за %d с: %s" % (n, TIMEOUT, board_state(prefix, children, label)[1]))
            fails += 1
            continue
        ms = int((time.perf_counter() - t0) * 1000)
        times.append(ms)
        print("%4d: ok, %d мс" % (n, ms))
        time.sleep(args.pause)

    print("\nЦиклов %d, успешно %d, ошибок %d" % (args.cycles, len(times), fails))
    if times:
        print("Время подключения, мс: min %d, среднее %d, max %d" % (min(times), sum(times) // len(times), max(times)))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
