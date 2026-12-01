#!/usr/bin/env python3
"""Grava uma lista de midia (onlinemedia.xml) dentro de um boot.dol do WitFLIX.

Uso: embed_conf.py boot.dol lista.xml saida.dol
A lista pode ser o arquivo completo ou so os <folder>/<link>.
O boot.dol gerado contem os enderecos da lista (e as senhas deles): nao publique.
"""
import sys
import xml.dom.minidom

MARKER = b"@@WITFLIX_CONF_SLOT@@"
SIZE = 8192


def build(text):
    text = text.lstrip("﻿").strip()
    if "<file" not in text:
        text = '<file app="WiiMC" version="3.1.0">\n%s\n</file>' % text
    if not text.startswith("<?xml"):
        text = '<?xml version="1.0" encoding="utf-8"?>\n' + text
    data = text.encode("utf-8")
    xml.dom.minidom.parseString(data)  # falha aqui se o XML estiver errado
    if len(data) >= SIZE:
        raise SystemExit("lista grande demais: %d bytes (maximo %d)" % (len(data), SIZE - 1))
    return data


def embed(dol, data):
    if dol.count(MARKER) != 1:
        raise SystemExit("o boot.dol nao tem o espaco reservado (ou ja foi preenchido)")
    at = dol.index(MARKER)
    if dol[at + len(MARKER):at + SIZE].strip(b"\0"):
        raise SystemExit("espaco reservado em formato inesperado")
    return dol[:at] + data.ljust(SIZE, b"\0") + dol[at + SIZE:]


if __name__ == "__main__":
    if len(sys.argv) != 4:
        raise SystemExit(__doc__)
    with open(sys.argv[2], encoding="utf-8-sig") as f:
        data = build(f.read())
    with open(sys.argv[1], "rb") as f:
        dol = f.read()
    out = embed(dol, data)
    with open(sys.argv[3], "wb") as f:
        f.write(out)
    print("ok: %d bytes de lista gravados" % len(data))
