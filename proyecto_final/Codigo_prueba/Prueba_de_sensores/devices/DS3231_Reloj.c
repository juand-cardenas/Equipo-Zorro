#include "DS3231_Reloj.h"
#include "i2c_sync.h"
#include "pico/stdlib.h"

#define RTC_I2C        i2c0

#define RTC_REINTENTOS  5
#define RTC_PAUSA_MS    30

#define REG_SEGUNDOS   0x00
#define REG_ALARMA1    0x07
#define REG_CONTROL    0x0E
#define REG_ESTADO     0x0F

#define CTRL_INTCN     0x04   // INT/SQW funciona como salida de alarma
#define CTRL_A1IE      0x01   // habilita la interrupción de la alarma 1
#define EST_OSF        0x80   // oscilador se detuvo: hora no confiable
#define EST_A1F        0x01
#define EST_A2F        0x02

static uint8_t bin2bcd(uint8_t v) { return (uint8_t)(((v / 10) << 4) | (v % 10)); }
static uint8_t bcd2bin(uint8_t v) { return (uint8_t)(((v >> 4) * 10) + (v & 0x0F)); }

static bool rtc_write(const uint8_t *b, size_t n) {
    for (int i = 0; i < RTC_REINTENTOS; i++) {
        if (i2c_sync_write(RTC_I2C, DS3231_Reloj_ADDR, b, n)) return true;
        sleep_ms(RTC_PAUSA_MS);
    }
    return false;
}

static bool rtc_read(uint8_t reg, uint8_t *d, size_t n) {
    for (int i = 0; i < RTC_REINTENTOS; i++) {
        if (i2c_sync_read_reg(RTC_I2C, DS3231_Reloj_ADDR, reg, d, n)) return true;
        sleep_ms(RTC_PAUSA_MS);
    }
    return false;
}



static uint8_t dia_semana(uint16_t y, uint8_t m, uint8_t d) {   // 1 = domingo
    static const uint8_t t[] = {0,3,2,5,0,3,5,1,4,6,2,4};
    if (m < 3) y -= 1;
    return (uint8_t)((y + y/4 - y/100 + y/400 + t[m-1] + d) % 7 + 1);
}

static bool leer_estado(uint8_t *est) {
    return rtc_read(REG_ESTADO, est, 1);
}

// Borra A1F/A2F sin tocar OSF. Suelta la línea INT.
static bool borrar_alarmas(void) {
    uint8_t est;
    if (!leer_estado(&est)) return false;
    uint8_t buf[2] = { REG_ESTADO, (uint8_t)(est & ~(EST_A1F | EST_A2F)) };
    return rtc_write( buf, 2);
}

bool DS3231_Reloj_init(void) {
    // EOSC=0 (oscilador activo también con pila), INTCN=1, A1IE=1, A2IE=0
    uint8_t buf[2] = { REG_CONTROL, CTRL_INTCN | CTRL_A1IE };
    return rtc_write( buf, 2);
}

bool DS3231_Reloj_hora_perdida(void) {
    uint8_t est;
    if (!leer_estado(&est)) return true;
    return (est & EST_OSF) != 0;
}

bool DS3231_Reloj_set_fecha(const DS3231_Reloj_fecha_t *f) {
    uint8_t buf[8] = {
        REG_SEGUNDOS,
        bin2bcd(f->seg),
        bin2bcd(f->min),
        bin2bcd(f->hora),                       // modo 24 h (bit 6 = 0)
        dia_semana(f->anio, f->mes, f->dia),
        bin2bcd(f->dia),
        bin2bcd(f->mes),
        bin2bcd((uint8_t)(f->anio - 2000))
    };
    if (!rtc_write( buf, 8)) return false;

    // Hora válida: limpiar OSF y alarmas
    uint8_t est[2] = { REG_ESTADO, 0x00 };
    return rtc_write(est, 2);
}

bool DS3231_Reloj_leer_fecha(DS3231_Reloj_fecha_t *f) {
    uint8_t d[7];
    if (!rtc_read( REG_SEGUNDOS, d, 7)) return false;

    f->seg  = bcd2bin(d[0] & 0x7F);
    f->min  = bcd2bin(d[1] & 0x7F);
    f->hora = bcd2bin(d[2] & 0x3F);
    f->dia  = bcd2bin(d[4] & 0x3F);
    f->mes  = bcd2bin(d[5] & 0x1F);
    f->anio = (uint16_t)(2000 + bcd2bin(d[6]));
    return true;
}

bool DS3231_Reloj_programar_alarma(const DS3231_Reloj_fecha_t *base, uint32_t segundos) {
    if (segundos == 0 || segundos >= 86400u) return false;

    uint32_t sod = (uint32_t)base->hora * 3600u + (uint32_t)base->min * 60u + base->seg;
    sod = (sod + segundos) % 86400u;

    // A1M1..A1M3 = 0 (compara seg, min y hora); A1M4 = 1 (ignora el día)
    uint8_t buf[5] = {
        REG_ALARMA1,
        bin2bcd((uint8_t)(sod % 60u)),
        bin2bcd((uint8_t)((sod / 60u) % 60u)),
        bin2bcd((uint8_t)(sod / 3600u)),
        0x80
    };
    if (!rtc_write( buf, 5)) return false;

    return borrar_alarmas();   // después de escribir: evita un disparo falso
}