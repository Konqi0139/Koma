# Koma ー駒ー

Gestor de íconos de escritorio transparente y ultraligero escrito en C (GTK3 + Cairo) para X11, diseñado para trabajar en conjunto con [Haikei](https://github.com) y [Keshiki](https://github.com).

## Características 🔥

- **100% C nativo:** Sin procesos pesados en segundo plano, consumo mínimo de RAM y arranque instantáneo.
- **Transparencia real RGBA (32-bit):** Renderiza íconos y etiquetas sobre wallpapers animados sin bloquear la reproducción de video.
- **Soporte Multi-Monitor:** Detecta y abarca la geometría virtual de todos los monitores activos mediante `GdkMonitor`.
- **Miniaturas integradas:** Soporte nativo para imágenes (`png`, `jpg`, `webp`, `gif`, `svg`, `bmp`) y videos (`mp4`, `mkv`, `webm`, `avi`, `mov`) usando caché XDG o `ffmpegthumbnailer`.
- **Interacción completa:** Selección múltiple (*rubberband* y `Ctrl+Clic`), arrastre en bloque con persistencia en `~/.config/koma/positions.conf`, menú contextual y atajos (`F2`, `Supr`, `Ctrl+A`).
- **Control de Z-Order:** Responde a `SIGUSR1` (`killall -USR1 koma`) para posicionarse por encima de `haikei` sin depender de herramientas externas.

## Dependencias

| Herramienta / Librería | Función en Koma | Estado |
| :--- | :--- | :--- |
| `libgtk-3-0` | Interfaz, renderizado Cairo y gestión de ventanas | **Requerido** |
| `ffmpegthumbnailer` | Generación de miniaturas para archivos de video | *Opcional* |

## Compilación e Instalación ⏬

Para Debian / Ubuntu / Linux Mint:

```bash
# 1. Instalar dependencias de compilación
sudo apt install build-essential libgtk-3-dev

# 2. Clonar y compilar
git clone https://github.com
cd Koma
make
sudo make install
```

También puedes generar un paquete `.deb` listo para instalar ejecutando `./build-deb.sh`.

## Uso y Opciones CLI

```bash
koma [OPCIONES]
```

| Opción | Argumento | Descripción |
| :--- | :--- | :--- |
| `-h`, `--help` | — | Muestra la ayuda y las opciones disponibles |
| `-v`, `--version` | — | Muestra la versión de Koma y sale |
| `-d`, `--dir` | `RUTA` | Especifica el directorio a mostrar (por defecto: `~/Escritorio`) |
| `--title` | `TITULO` | Define el título de la ventana X11 (por defecto: `Koma`) |
| `--class` | `CLASE` | Define la propiedad `WM_CLASS` de la ventana X11 |

### Ejemplos
```bash
# Iniciar con los valores por defecto (~/Escritorio)
koma

# Mostrar una carpeta personalizada en el escritorio
koma -d ~/Directorio

# Definir título y clase X11 personalizados
koma --title "koma" --class "KomaDesktop"
```

## Integración con Keshiki

En **Keshiki** (v1.1.5+), activa la opción **"Iniciar wallpaper debajo del escritorio"** en el menú de opciones. Keshiki iniciará `koma` automáticamente y enviará `SIGUSR1` para mantener tus íconos visibles sobre el fondo animado.

## Contribuidores ✨

- **S.Konqi0139** (Creador y desarrollador principal)

## Licencia

Distribuido bajo la licencia **GPL-3.0**.
