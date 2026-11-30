/* DFU передаёт блоки в fw_block() и завершает запись через fw_finish().
 * Перед запуском fw_app_entry() проверяет записанное приложение. */
#include <stdbool.h>
#include <string.h>
#include "flash_writer.h"
#include "boot_config.h"

/* Состояние одной записи. После ошибки fw_block() и fw_finish() возвращают
 * тот же код, пока fw_begin() не начнёт новую запись. */
enum { FW_STATE_READY, FW_STATE_WRITING };

typedef struct {
    uint32_t committed_bytes;    /* байты, записанные и проверенные чтением */
    uint32_t original_reset;     /* Reset_Handler из исходного BIN */
    uint32_t staged_crc;         /* CRC данных с подменённым Reset_Handler */
#if BOOT_HOST_CRC
    uint32_t received_file_crc;  /* CRC исходных байтов, до подмены вектора */
    uint32_t expected_size;      /* длина, сообщённая браузером */
    uint32_t expected_crc;       /* CRC, сообщённая браузером */
    bool have_expected;          /* Получили длину и CRC для этой записи. */
    bool stay_after_write;
#endif
    uint8_t state;
    uint32_t page[BOOT_PAGE_SIZE / 4]; /* Буфер страницы в статической памяти. */
} firmware_session_t;

static firmware_session_t session;
static uint32_t upload_size;

#if defined(__CC_ARM)
#define FLASH_INLINE static __forceinline
#else
#define FLASH_INLINE static inline __attribute__((always_inline))
#endif
/* На плате читаем Flash по адресу, в тестах используем её модель. */
FLASH_INLINE uint32_t read_word(uint32_t addr)
{
#if defined(__arm__) || defined(__thumb__) || defined(__CC_ARM)
    return *(const volatile uint32_t *)addr;
#else
    uint32_t value;
    memcpy(&value, flash_hw_ptr(addr), sizeof value);
    return value;
#endif
}
FLASH_INLINE uint32_t loader_entry(void)
{
    return read_word(BOOT_LOADER_BASE + 4u);
}
/* CRC32/ISO-HDLC, отражённый полином 0xEDB88320. Храним CRC до финального XOR. */
static uint32_t crc_update(uint32_t crc, const uint8_t *bytes, uint32_t size)
{
    while (size--) {
        crc ^= *bytes++;
        for (unsigned bit = 0; bit < 8; bit++)
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return crc;
}
/* Запоминаем первую ошибку до начала новой записи. */
uint8_t fw_fail(uint8_t error)
{
    if (session.state <= FW_STATE_WRITING)
        session.state = error;
    return session.state;
}
void fw_begin(void)
{
    session.state = FW_STATE_READY;
    session.committed_bytes = 0;
    upload_size = 0;
#if BOOT_HOST_CRC
    session.have_expected = 0;
#endif
}
#if BOOT_HOST_CRC
void fw_set_expected(uint32_t length, uint32_t crc, bool stay)
{
    session.expected_size = length;
    session.expected_crc = crc;
    session.stay_after_write = stay;
    session.have_expected = true;
}

bool fw_stay_after_write(void)
{
    return session.have_expected ? session.stay_after_write : BOOT_DFU_STAY_AFTER_WRITE;
}
#endif
/* После неполного последнего блока следующий номер округляется вверх. */
uint16_t fw_next_block(void)
{
    return (uint16_t)((session.committed_bytes + BOOT_PAGE_SIZE - 1u) / BOOT_PAGE_SIZE);
}
/* entry хранит нечётный адрес Thumb. Строгая верхняя граница
 * оставляет в образе место для первого полуслова по адресу входа. */
static bool reset_in_image(uint32_t entry, uint32_t size)
{
    return entry - (BOOT_APP_BASE + BOOT_HEADER_SIZE) < size - BOOT_HEADER_SIZE;
}

__attribute__((noinline)) bool fw_vectors_valid(uint32_t sp, uint32_t reset, uint32_t size)
{
    return sp - (BOOT_RAM_BASE + 0x100u) <= BOOT_RAM_END - BOOT_RAM_BASE - 0x100u &&
           !(sp & 7u) && (reset & 1u) && reset_in_image(reset, size);
}

#if !defined(__CC_ARM) && !defined(__arm__) && !defined(__thumb__)
uint32_t fw_app_sp(void)
{
    return read_word(BOOT_APP_BASE);
}
#endif
/* Принимаем обычный BIN без служебных полей загрузчика. */
static bool input_metadata_valid(uint32_t size, uint32_t crc)
{
    return size - BOOT_HEADER_SIZE <= BOOT_APP_SIZE - BOOT_HEADER_SIZE ||
           ((size == 0 || size == BOOT_NO_APP) && (crc == 0 || crc == BOOT_NO_APP));
}

/* Для проверки CRC считаем слова 7–9 стёртыми, как до подтверждения.
 * Исходный Reset_Handler добавляем в расчёт отдельно. */
static uint32_t image_crc(uint32_t size, uint32_t entry)
{
    const uint32_t prefix_size = BOOT_VEC_SAVED * 4u;
    const uint8_t *const image = flash_hw_ptr(BOOT_APP_BASE);
    static const uint32_t erased_metadata[] = {BOOT_NO_APP, BOOT_NO_APP, BOOT_NO_APP};

    uint32_t crc = crc_update(0xFFFFFFFFu, image, prefix_size);
    crc = crc_update(crc, (const uint8_t *)erased_metadata, sizeof erased_metadata);
    crc = crc_update(crc, image + BOOT_HEADER_SIZE, size - BOOT_HEADER_SIZE);
    return crc_update(crc, (const uint8_t *)&entry, sizeof entry);
}
/* Возвращаем адрес входа, только если приложение прошло проверку. */
uint32_t fw_app_entry(void)
{
    const uint32_t entry = read_word(BOOT_APP_BASE + 4u * BOOT_VEC_SAVED);
    const uint32_t size = read_word(BOOT_APP_BASE + 4u * BOOT_VEC_LENGTH);
    const uint32_t crc = read_word(BOOT_APP_BASE + 4u * BOOT_VEC_CRC);

    /* Слово 1 обязано по-прежнему направлять ядро в загрузчик. */
    if (read_word(BOOT_APP_BASE + 4u) != loader_entry() ||
        size - BOOT_HEADER_SIZE > BOOT_APP_SIZE - BOOT_HEADER_SIZE ||
        !fw_vectors_valid(fw_app_sp(), entry, size) || image_crc(size, entry) != crc)
        return 0;

    return entry;
}

/* При чтении возвращаем подтверждённое приложение в формате BIN для BOOT_APP_BASE. */
uint16_t fw_read_block(uint16_t block, uint8_t *data, uint16_t length)
{
    if (session.state != FW_STATE_READY || length != BOOT_PAGE_SIZE)
        return 0;
    uint32_t entry = 0;
    if (block == 0) {
        entry = fw_app_entry();
        upload_size = entry ? read_word(BOOT_APP_BASE + 4u * BOOT_VEC_LENGTH) : 0;
    }

    const uint32_t offset = (uint32_t)block * BOOT_PAGE_SIZE;
    if (offset >= upload_size)
        return 0;
    const uint32_t remaining = upload_size - offset;
    if (remaining < length)
        length = (uint16_t)remaining;
    memcpy(data, flash_hw_ptr(BOOT_APP_BASE + offset), length);
    if (entry) {
        memcpy(data + 4u * BOOT_VEC_RESET, &entry, sizeof entry);
        memset(data + 4u * BOOT_VEC_SAVED, 0, BOOT_HEADER_SIZE - 4u * BOOT_VEC_SAVED);
    }
    return length;
}

static uint8_t erase_page(uint32_t addr)
{
    flash_hw_erase_page(addr);
    for (uint32_t i = 0; i < BOOT_PAGE_SIZE; i += 4)
        if (read_word(addr + i) != BOOT_NO_APP) return fw_fail(FW_ERR_WRITE);
    return FW_OK;
}
static uint8_t program_page(uint32_t addr, uint32_t size)
{
    for (uint32_t i = 0; i < size; i += 4) {
        uint32_t value = session.page[i / 4u];
        if (value != BOOT_NO_APP) flash_hw_program_word(addr + i, value);
    }
    /* Сверяем и байты 0xFF, которыми дополнили последнее слово. */
    for (uint32_t i = 0; i < size; i += 4)
        if (read_word(addr + i) != session.page[i / 4u]) return fw_fail(FW_ERR_VERIFY);
    return FW_OK;
}
/* Проверяем заголовок первого блока до стирания первой страницы. */
FLASH_INLINE uint8_t prepare_first_page(uint32_t size)
{
    if (size < BOOT_HEADER_SIZE)
        return fw_fail(FW_ERR_FIRMWARE);

    const uint32_t sp = session.page[BOOT_VEC_SP];
    const uint32_t entry = session.page[BOOT_VEC_RESET];
    const uint32_t saved = session.page[BOOT_VEC_SAVED];
    const uint32_t old_size = session.page[BOOT_VEC_LENGTH];
    const uint32_t old_crc = session.page[BOOT_VEC_CRC];

    if (!fw_vectors_valid(sp, entry, size == BOOT_PAGE_SIZE ? BOOT_APP_SIZE : size) ||
        (saved != 0 && saved != BOOT_NO_APP) ||
        !input_metadata_valid(old_size, old_crc))
        return fw_fail(FW_ERR_FIRMWARE);

    session.original_reset = entry;
    session.page[BOOT_VEC_RESET] = loader_entry();
    /* Оставляем слова 7–9 стёртыми до fw_finish(). */
    session.page[BOOT_VEC_SAVED] = session.page[BOOT_VEC_CRC] =
        session.page[BOOT_VEC_LENGTH] = BOOT_NO_APP;
    session.staged_crc = 0xFFFFFFFFu;
    session.state = FW_STATE_WRITING;
    return FW_OK;
}

/* Проверяем блок, пишем его во Flash и сверяем запись чтением. */
uint8_t fw_block(uint16_t block, const uint8_t *data, uint32_t size)
{

    if (session.state > FW_STATE_WRITING)
        return session.state;

    /* Блоки должны идти по порядку и помещаться в область приложения. */
    if (!data || !size || size > BOOT_PAGE_SIZE ||
        (uint32_t)block * BOOT_PAGE_SIZE != session.committed_bytes ||
        (block && session.state != FW_STATE_WRITING) ||
        block >= BOOT_APP_SIZE / BOOT_PAGE_SIZE)
        return fw_fail(FW_ERR_ADDRESS);

#if BOOT_HOST_CRC
    /* Считаем CRC входного файла до замены вектора сброса. */
    session.received_file_crc = crc_update(
        block ? session.received_file_crc : 0xFFFFFFFFu, data, size);
#endif

    upload_size = 0;

    /* Собираем страницу в ОЗУ. Последнее слово дополняем байтами 0xFF. */
    session.page[(size - 1u) / 4u] = BOOT_NO_APP;
    memcpy(session.page, data, size);
    if (block == 0 && prepare_first_page(size) != FW_OK)
        return session.state;


    const uint32_t addr = BOOT_APP_BASE + session.committed_bytes;
    if (erase_page(addr) != FW_OK || program_page(addr, size) != FW_OK)
        return session.state;

    /* Учитываем страницу в CRC и длине, только когда сверили запись. */
    session.staged_crc = crc_update(session.staged_crc, (const uint8_t *)session.page, size);
    session.committed_bytes += size;
    return FW_OK;
}

/* Дописываем служебное слово без стирания страницы. */
static __attribute__((noinline)) bool commit_word(uint32_t addr, uint32_t value)
{
    if (value != BOOT_NO_APP) flash_hw_program_word(addr, value);
    return read_word(addr) == value;
}
/* Ещё раз проверяем образ перед тем, как разрешить его запуск. */
uint8_t fw_finish(void)
{
    if (session.state > FW_STATE_WRITING)
        return session.state;
    if (session.state != FW_STATE_WRITING)
        return FW_ERR_NOTDONE;

    /* Адрес Reset_Handler должен попадать в записанный образ. */
    if (!reset_in_image(session.original_reset, session.committed_bytes))
        return fw_fail(FW_ERR_FIRMWARE);

    /* Заново считаем CRC по Flash и сравниваем с CRC принятых блоков. */
    if (crc_update(0xFFFFFFFFu, flash_hw_ptr(BOOT_APP_BASE), session.committed_bytes) !=
        session.staged_crc)
        return fw_fail(FW_ERR_VERIFY);

#if BOOT_HOST_CRC
    /* Если браузер передал длину и CRC файла, сверяем их здесь. */
    if (session.have_expected &&
        (session.committed_bytes != session.expected_size ||
         (session.received_file_crc ^ 0xFFFFFFFFu) != session.expected_crc))
        return fw_fail(FW_ERR_VERIFY);
#endif

    /* Сначала пишем длину в слово 9 и CRC в слово 8. Исходный Reset_Handler
     * пишем последним, в слово 7. Пока оно стёрто, приложение не запустится.
     * Первую страницу повторно не стираем. */
    const uint32_t crc = crc_update(session.staged_crc,
                                    (const uint8_t *)&session.original_reset, 4);
    if (!commit_word(BOOT_APP_BASE + 4u * BOOT_VEC_LENGTH, session.committed_bytes) ||
        !commit_word(BOOT_APP_BASE + 4u * BOOT_VEC_CRC, crc) ||
        !commit_word(BOOT_APP_BASE + 4u * BOOT_VEC_SAVED, session.original_reset))
        return fw_fail(FW_ERR_VERIFY);

    session.state = FW_STATE_READY;
    return FW_OK;
}
