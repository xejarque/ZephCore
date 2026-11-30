<p align="center"><img src="custom_builder_web/assets/zephtacore-mark.png" alt="" width="76"></p>

# ZephtaCore

**Firmware LoRa abierto para MeshCore y Meshtastic en una sola radio.** Está construido sobre Zephyr y se basa en [ZephCore](https://github.com/liquidraver/ZephCore).

[**Instalar ZephtaCore**](https://xejarque.github.io/ZephtaCore/flasher.html) · [Web del proyecto](https://xejarque.github.io/ZephtaCore/) · [Características](https://xejarque.github.io/ZephtaCore/#caracteristicas) · [Ayuda](https://xejarque.github.io/ZephtaCore/docs/) · [Versiones](https://github.com/xejarque/ZephtaCore/releases) · [English](README.md)

## Beta pública

- **Companion.** Empareja con la app MeshCore. Los canales Meshtastic aparecen junto a los de MeshCore y los mensajes directos Meshtastic compatibles llegan a la misma app.
- **Repetidor.** Retransmite ambas redes y ajusta por separado qué reenvía en cada una. Configura el nodo por USB y consulta su estado desde la consola serie.
- **ThinkNode M1.** Su dashboard de tinta electrónica muestra la actividad de MeshCore y Meshtastic en paralelo.

### Primeros pasos

1. Abre [Instalar](https://xejarque.github.io/ZephtaCore/flasher.html). Selecciona la revisión exacta de la placa y el rol. Para USB serie, usa Chrome o Edge en un ordenador. También puedes descargar el firmware en [Releases](https://github.com/xejarque/ZephtaCore/releases).
2. Sigue la [guía de primeros pasos](https://xejarque.github.io/ZephtaCore/docs/guia-inicio.html) o la [guía del repetidor](https://xejarque.github.io/ZephtaCore/docs/repetidor-solar.html).
3. Abre [Configurar](https://xejarque.github.io/ZephtaCore/builder.html) si quieres preparar los ajustes del nodo. El perfil de radio predeterminado es el de la red de Cataluña (869,618 MHz, ancho de banda de 62,5 kHz, SF7, CR 4/6). Usa los mismos parámetros y ajustes de canal que los dispositivos con los que quieras comunicarte.

Consulta la [guía de migración y copias de seguridad](https://xejarque.github.io/ZephtaCore/docs/guia-inicio.html#datos) antes de cambiar de firmware o rol.

## Hardware

ZephtaCore se ha ejecutado en GAT562, Heltec V3, Heltec V4, Heltec T114, ThinkNode M1, ProMicro y SenseCAP T1000‑E con el preset de la red de Cataluña.

> [!NOTE]
> SenseCAP T1000‑E: se han observado pérdidas de paquetes Meshtastic cuando la señal recibida es muy fuerte.

Consulta la [lista de placas](docs/supported_boards.md) para ver los modelos y [el instalador](https://xejarque.github.io/ZephtaCore/flasher.html) para comprobar los binarios disponibles en la beta.

## Desarrollo e incidencias

[Reporta un fallo](https://github.com/xejarque/ZephtaCore/issues/new/choose) con la placa, el rol, la versión de firmware y los pasos para reproducirlo. Para informes privados, sigue la [política de seguridad](SECURITY.md).

- [Guía de compilación](docs/BUILDING.md) y [pruebas de host](tests/README.md)
- [Referencia CLI](docs/CLI_commands.md) y [soporte Meshtastic](docs/zephtacore/README.md)
- [Arquitectura](docs/ARCHITECTURE.md), [diseño](docs/DESIGN.md) y [notas de versión](releasenotes/)

## Créditos y licencia

ZephtaCore se basa en [ZephCore](https://github.com/liquidraver/ZephCore), [MeshCore](https://github.com/meshcore-dev/MeshCore) y [Zephyr](https://zephyrproject.org/). Gracias a las comunidades de MeshCore y Meshtastic. Consulta [LICENSE](LICENSE) para la licencia MIT y los avisos de código, parches y recursos de terceros.
