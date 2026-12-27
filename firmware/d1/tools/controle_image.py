#!/usr/bin/env python3
"""Contrôle hors ligne d'une image combinée PlatformIO d1_mini_pro (Arduino 3.1.2).
Ne modifie aucun fichier et n'ouvre aucun port série. Les contrôles d'intégrité
ne constituent pas une signature ; conserver l'empreinte publiée séparément.
"""
import argparse
import hashlib
import operator
import struct
from functools import reduce
from pathlib import Path

SECTOR = 0x1000
LIMIT = 0x49000  # Premier secteur à préserver ; eboot est déjà dans le fichier.


def sector_end(size):
    return (size + SECTOR - 1) // SECTOR * SECTOR


def require(ok, note):
    if not ok:
        raise ValueError(note)


def crc8266(data):
    # Même convention que tools/elf2bin.py du coeur ESP8266 : MSB, sans inversion finale.
    crc = 0xffffffff
    for b in data:
        crc ^= b << 24
        for _ in range(8):
            crc = ((crc << 1) ^ (0x04c11db7 if crc & 0x80000000 else 0)) & 0xffffffff
    return crc


def image(data, start, count, entry, end):
    magic, n, mode, size_freq, ip = struct.unpack_from('<BBBBI', data, start)
    require((magic,n,mode,size_freq,ip) == (0xe9,count,2,0x90,entry), 'Cible, mode ou entrée incorrects')
    pos = start + 8
    chk = 0xef
    for idx in range(n):
        addr, size = struct.unpack_from('<II', data, pos)
        pos += 8
        require(size > 0 and pos+size <= end, 'Segment hors limites')
        if start and idx == 0:
            require(addr == 0x40201010 and size >= 8, 'Début IROM inattendu')
        chk = reduce(operator.xor, data[pos:pos+size], chk)
        pos += size
    at = pos | 15
    require(at < end and not any(data[pos:at]), 'Remplissage incorrect')
    require(data[at] == chk, 'Somme de segment incorrecte')
    if start:
        require(at+1 == end, 'Fin inattendue')
    return chk


def verify(data, *, report=True):
    end = sector_end(len(data))
    require(end <= LIMIT, f'Image de {len(data)} octets : fin arrondie {end:#x} > limite {LIMIT:#x}')
    require(len(data) > 0x1018, 'Image tronquée')
    size, stored = struct.unpack_from('<II', data, 0x1010)
    require(size == len(data), 'Taille Arduino incohérente')
    # Arduino ajoute ces deux mots APRÈS les sommes XOR ; l’ELF les initialise à zéro.
    # La CRC intégrale est vérifiée avant tout contrôle des segments de l’ELF.
    original = data[:0x1010] + bytes(8) + data[0x1018:]
    require(crc8266(original) == stored, 'CRC32 Arduino incorrecte')
    boot = image(original, 0, 2, 0x4010f480, 4096)
    app = image(original, 4096, 5, 0x401000c0, size)
    if report:
        print(f'OK D1 mini Pro DIO 16MB/40MHz | {size} octets | CRC Arduino {stored:08x} | eboot {boot:02x} | application avant insertion CRC {app:02x}')
        print(f'Fin exclusive par secteurs : {end:#x} ; marge brute : {LIMIT-size} octets')
        print('SHA256', hashlib.sha256(data).hexdigest())


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('bin', type=Path)
    try:
        verify(p.parse_args().bin.read_bytes())
    except (ValueError, OSError, struct.error) as error:
        p.error(str(error))
