<div align="center">

# pascal-P5_stack_vm

**Un compilador de Pascal ISO 7185 para microcontroladores, dirigido a una máquina virtual de pila sin modificar.**

[English](README.md) · **Español**

![Lenguaje: Pascal ISO 7185](https://img.shields.io/badge/lenguaje-Pascal%20ISO%207185-blue)
![Compilador: Python 3](https://img.shields.io/badge/compilador-Python%203-3776AB)
![Runtime: C](https://img.shields.io/badge/runtime-C-555555)
![Tests: 428/428](https://img.shields.io/badge/tests%20est%C3%A1ndar-428%2F428-brightgreen)
![Aritmética: 32 bits por defecto](https://img.shields.io/badge/aritm%C3%A9tica-32%20bits%20(64%20opcional)-orange)

</div>

---

## Índice

1. [¿Qué es esto?](#1-qué-es-esto)
2. [Características](#2-características)
3. [Cómo funciona](#3-cómo-funciona)
4. [Requisitos](#4-requisitos)
5. [Inicio rápido](#5-inicio-rápido)
6. [Uso del compilador](#6-uso-del-compilador)
7. [El dialecto de Pascal](#7-el-dialecto-de-pascal)
8. [Dimensionar el destino: pila, memoria, flash](#8-dimensionar-el-destino-pila-memoria-flash)
9. [Aritmética de 32 y de 64 bits](#9-aritmética-de-32-y-de-64-bits)
10. [Grupos de servicios: pagas solo por lo que usas](#10-grupos-de-servicios-pagas-solo-por-lo-que-usas)
11. [El optimizador](#11-el-optimizador)
12. [Diagnósticos y errores en ejecución](#12-diagnósticos-y-errores-en-ejecución)
13. [Llamar a C desde Pascal: rutinas `external`](#13-llamar-a-c-desde-pascal-rutinas-external)
14. [Acceso al hardware: la HAL](#14-acceso-al-hardware-la-hal)
15. [Demo interactiva: *Adivina el número*](#15-demo-interactiva-adivina-el-número)
16. [Pruebas](#16-pruebas)
17. [Estructura del repositorio](#17-estructura-del-repositorio)
18. [Documentación](#18-documentación)
19. [Limitaciones conocidas](#19-limitaciones-conocidas)
20. [Contribuir y estilo de código](#20-contribuir-y-estilo-de-código)
21. [Licencia y autor](#21-licencia-y-autor)

---

## 1. ¿Qué es esto?

`p5c` compila **Pascal ISO 7185** (el dialecto de la implementación de referencia Pascal-P5 1.4.x) a bytecode para
[`stack_vm`](stack_vm/), una máquina virtual de pila pequeña y predecible, pensada para lenguajes de scripting en
microcontroladores. **La VM nunca se modifica**: todo lo que Pascal necesita y la VM no puede expresar de forma nativa lo
aporta un runtime de Pascal (`ffi_pascal/`) que se conecta a la VM mediante su interfaz de funciones externas (FFI).

El resultado de una compilación es una **imagen de programa** compacta (`.bin`) que se guarda en la memoria de solo
lectura de un microcontrolador y se ejecuta con un pequeño **runner** (la VM + el runtime de Pascal y, opcionalmente, la
capa de abstracción de hardware). Para desarrollar, la misma imagen se ejecuta sin cambios en Linux.

El proyecto gira en torno a una idea: **una cadena de herramientas Pascal para chips con muy poca RAM y flash**. Por eso:

- al final de cada compilación el compilador informa el **stack, la profundidad de llamadas, la memoria y la flash
  mínimos exactos** que necesita el programa;
- todo el runtime que un programa no usa puede **dejarse fuera del runner**;
- la aritmética es de **32 bits por defecto**, como la VM; la de 64 bits es opcional;
- el compilador está validado con la **suite de pruebas estándar de ISO 7185**: pasan 428 de 428 pruebas.

---

## 2. Características

**Compilador (`p5c/`, Python 3, sin dependencias de terceros)**

- **ISO 7185** completo según Pascal-P5 1.4.x: registros con variantes, conjuntos, ficheros, punteros, parámetros
  procedurales y funcionales, `goto` (también fuera de una rutina) y `with`.
- **Los mismos errores que el compilador de referencia**: mismos números de error en las mismas líneas, con fichero,
  línea, columna, la línea de código, un cursor `^` y una sugerencia para corregirlo.
- Una tubería limpia con **un fichero por fase**: ficheros include → lexer → parser → IR de pila → optimizador →
  empaquetador → generador de código → imagen.
- **Tres niveles de optimización** (`-O0`, `-O1`, `-O2`); todos conservan cada comprobación en ejecución del programa.
- **Cuatro ficheros de salida** por compilación: `.bin` (imagen), `.map` (mapa de líneas para los errores en ejecución),
  `.asm` (el código como mnemónicos legibles de la VM, ensamblable con el ensamblador de `stack_vm/`) y `.report.json`
  (recursos, grupos, tamaño de la imagen).
- **Informe de recursos**: `VM_THREAD_STACK_SIZE`, `VM_THREAD_MAX_CALL_DEPTH`, `PAS_MEM_CELLS` y `PAS_MAX_FILES`
  mínimos, más el tamaño de la imagen. Los programas recursivos reciben una fórmula en la profundidad de recursión `D`.
- **Ficheros include**: `{$include 'fichero'}`, con ruta de búsqueda y errores localizados dentro de los ficheros incluidos.
- **Extensiones más allá de ISO 7185** (todas opcionales; ninguna rompe un programa estándar):
  - `case` con cláusula por defecto (`otherwise` o `default`).
  - Rutinas `external`: llaman a funciones del host escritas en C como procedimientos y funciones normales de Pascal.
  - El tipo predeclarado `uint32` (0 a 4294967295), el tipo de todos los valores de 32 bits sin signo de la HAL, y los tipos
    enteros de ancho fijo de `<stdint.h>`: `int8_t`, `int16_t`, `int32_t`, `int64_t`, `uint8_t`, `uint16_t`, `uint32_t`,
    `uint64_t` (los de 64 bits solo con `--real64`).
  - Expresiones constantes en declaraciones `const`, subrangos (`0..n - 1`), etiquetas de `case` y etiquetas de variante.
  - Operaciones de bits sobre palabras de 32 bits mediante la HAL (`hal_bit_and`, `hal_bit_shl`, `hal_bit_rol`,
    `hal_bit_count`, …).

**Runtime (`ffi_pascal/`, `runtime/`, C)**

- Los datos de Pascal viven en una memoria de celdas con comprobación: **toda lectura de una variable indefinida es un
  error en ejecución**, como exige el estándar.
- **Grupos de servicios** (`math`, `real`, `arith`, `ordinal`, `heap`, `pack`, `file`, `text`, `realio`): se puede
  construir un runner solo con los grupos que necesitan sus programas.
- Un runner se dimensiona al byte para un destino pequeño (`STACK_SIZE`, `CALL_DEPTH`, `MEM_CELLS`, `MAX_FILES`).
- Compilación opcional `--real64` con reales IEEE de doble precisión.

**Capa de abstracción de hardware (`hal_mcu/`, `hal_mcu_ffi/`)**

- Una única cabecera C, `hal_mcu.h`, es el contrato entre una aplicación y un chip: GPIO, UART, SPI, I2C, ADC, DAC, PWM,
  temporizadores, contadores, interrupciones, watchdog, NVM, flash, RTC, CAN, RNG, I2S, USB CDC, DMA, 1-Wire, Wi-Fi,
  sockets, BLE, Bluetooth SPP y servicios del sistema.
- **263 rutinas Pascal** (189 funciones primitivas de la HAL más auxiliares) en **25 módulos**, utilizables desde Pascal.
- Un **puerto `dummy` completo para Linux** (servicios reales del sistema operativo donde existen, hardware simulado en el
  resto) para desarrollar sin placa, y un **puerto `example`** que muestra cómo escribir uno para un chip real.

---

## 3. Cómo funciona

<p align="center"><img src="images/architecture_es.png" alt="Tubería del compilador y arquitectura del runner" width="900"></p>

Decisiones de diseño clave:

- **La VM solo ejecuta control de flujo.** Todos los datos de Pascal (variables, marcos, arrays, registros, conjuntos,
  ficheros, reales) viven en la memoria del runtime gestionada por `ffi_pascal/`. Cada operación de Pascal que la VM no
  puede expresar es un *servicio* invocado mediante `CALL_FOREIGN`.
- **Agrupación en lotes.** Un paso de la VM cuesta mucho más que una llamada a un servicio, así que el empaquetador
  agrupa los servicios de cada bloque básico en una única llamada `FFI_BATCH`. Esto elimina cerca del 90 % de los pasos
  de VM de los benchmarks.
- **Las llamadas de Pascal son servicios** (`CALLS`, `RETS`, `RETSV`), porque los `CALL`/`RETURN` propios de la VM son más
  lentos que un salto.
- **Compilador y runner comparten un único contrato**: `ffi_pascal/ffi_abi.h`. El compilador lee de esa cabecera los
  números de servicio, los grupos y los efectos sobre la pila, de modo que ambos lados siempre coinciden.

Las fases del compilador, fichero por fichero:

| Fase | Ficheros | Resultado |
|------|----------|-----------|
| Ficheros include | `p5c/include.py` | Fuente con `{$include}` expandido + mapa de líneas |
| Lexer | `p5c/lexer.py` | Tokens con línea, columna y ortografía |
| Parser | `parser_base.py`, `parse_decl.py`, `parse_expr.py`, `parse_std.py`, `parse_stmt.py`, `parse_block.py` | AST tipado, tablas de símbolos |
| Generación de IR | `irgen_base.py`, `irgen_expr.py`, `irgen_stmt.py`, `irgen.py` | IR de pila |
| Optimizador | `optimizer.py`, `opt_common.py`, `opt_peephole.py`, `opt_flow.py` | IR optimizado |
| Empaquetador | `pack.py` | Servicios agrupados en llamadas `FFI_BATCH` |
| Generación de código | `codegen.py`, `vmisa.py` | Imagen `.bin` y `.map` |
| Salida en ensamblador | `asmgen.py` | `.asm` |
| Verificador de IR | `irverify.py` | Comprueba etiquetas, profundidad de pila y clases de valor (`--verify-ir`) |
| Análisis de pila | `stackdepth.py` | Pila, profundidad de llamadas y memoria mínimas |
| Driver | `driver.py`, `__main__.py` | Línea de comandos, códigos de salida, ficheros de salida |

---

## 4. Requisitos

| Herramienta | Para qué |
|-------------|----------|
| Python 3.8 o posterior | el compilador `p5c` y los scripts de prueba |
| `gcc` (u otro compilador C con extensiones GNU C23, `-std=gnu2x`) y `make` | construir el runner |
| Un host POSIX (Linux) | ejecutar programas en tu computadora y el puerto HAL dummy |

`p5c` no tiene más dependencias que la biblioteca estándar de Python. No hace falta instalar nada: se ejecuta desde la
raíz del proyecto.

---

## 5. Inicio rápido

Todo se ejecuta **desde la raíz del proyecto**.

```sh
# 1. Construir el runner (VM + runtime de Pascal) -> build/runtime/runvm
make -C runtime

# 2. Escribir un programa
cat > hello.pas <<'EOF'
program hello(output);

function fact(n: integer): integer;
begin
  if n <= 1 then fact := 1 else fact := n * fact(n - 1)
end;

begin
  writeln('Hello, 10! = ', fact(10):1)
end.
EOF

# 3. Compilarlo -> build/hello.bin, .map, .asm, .report.json
python3 -m p5c hello.pas -o build/hello

# 4. Ejecutarlo
build/runtime/runvm build/hello.bin build/hello.map
```

El compilador muestra lo que el programa necesita del destino:

```
VM resources: VM_THREAD_STACK_SIZE >= 5 + 1 * D (value stack slots), VM_THREAD_MAX_CALL_DEPTH >= 6 + 1 * D (call frames), PAS_MEM_CELLS >= 11 + 3 * D (memory cells)
  D is the number of nested recursive calls at run time (N nested activations make D = N - 1);
  recursive routines: fact
  PAS_MEM_CELLS counts the frames; the heap (blocks of `new`, buffers of files) needs more cells on top
Service groups of the runtime that the program needs: file, text
Program image: 194 bytes (header 36, code 62, batches 66, tables 16, strings 14)
```

y el runner imprime la salida del programa:

```
Hello, 10! = 3628800
```

Ejecutar toda la suite de pruebas estándar (unos 10 segundos):

```sh
python3 tests/standard.py
```

> **¿Dónde van los ficheros?** Todo lo que construye un `Makefile` va al directorio `build/` en la raíz del proyecto, en
> un subdirectorio con el nombre del directorio construido (`build/runtime/`, `build/hal_mcu_ffi/`, …). Los directorios
> de fuentes permanecen limpios. `make BUILD_ROOT=<dir>` (o la variable de entorno del mismo nombre, que también leen los
> scripts de prueba) usa otro directorio; `rm -rf build` elimina todos los resultados de la construcción.

---

## 6. Uso del compilador

```
python3 -m p5c FICHERO [-o BASE] [-O 0|1|2] [-I DIR] [--emit-ir] [--emit-lst] [--verify-ir] [--real64] [-q] [--debug]
```

| Opción | Significado |
|--------|-------------|
| `-o BASE` | Nombre base de salida, sin extensión (`BASE.bin`, `BASE.map`, `BASE.asm`, `BASE.report.json`) |
| `-O 0\|1\|2` | Nivel de optimización; **2 por defecto** (ver [El optimizador](#11-el-optimizador)) |
| `-I DIR` | Directorio donde se buscan los `{$include 'fichero'}`; repetible |
| `--emit-ir` | Escribe además el IR optimizado en `BASE.ir` |
| `--emit-lst` | Escribe además un listado del IR en `BASE.lst` |
| `--verify-ir` | Ejecuta el verificador de IR tras la generación y tras la optimización |
| `--real64` | Reales de 64 bits; el programa debe ejecutarse entonces en `runvm64` (ver [32 y 64 bits](#9-aritmética-de-32-y-de-64-bits)) |
| `-q` | No imprime los recursos que necesita el programa |
| `--debug` | Deja que los errores internos del compilador muestren la traza de Python |

**Código de salida:** `0` éxito · `1` el programa tiene errores · `2` no se puede leer la fuente · `3` error interno.

### Ficheros generados

| Fichero | Contenido |
|---------|-----------|
| `BASE.bin` | La **imagen del programa**: cabecera de 36 bytes, código, lotes empaquetados, tablas de constantes y cadenas. Esto es lo que se graba en la flash. |
| `BASE.map` | Relaciona direcciones de código con líneas fuente. Opcional en ejecución; sirve para localizar errores en ejecución. |
| `BASE.asm` | El código de la imagen como mnemónicos de la VM, con la sintaxis del ensamblador de `stack_vm/`; ensamblarlo reproduce el código de la imagen byte a byte. Cada rutina tiene un encabezado y la línea fuente de Pascal aparece como comentario. |
| `BASE.report.json` | Informe legible por máquina: `vm_resources`, `groups`, `image`, contadores del optimizador. |

### Ejecutar un programa

```sh
build/runtime/runvm programa.bin [programa.map]    # lee stdin, escribe stdout
build/runtime/runvm --stats programa.bin           # imprime además pasos de VM y celdas de memoria usadas (stderr)
```

Un runner rechaza una imagen compilada para otro ancho de aritmética, o que necesita un grupo de servicios con el que el
runner no se construyó.

---

## 7. El dialecto de Pascal

El lenguaje es **ISO 7185**, el mismo que el del compilador de referencia Pascal-P5.

### Estructura de un programa

El estándar fija el orden de las declaraciones: `label`, `const`, `type`, `var` y después las rutinas.

```pascal
program nombre(input, output);
label ...;
const ...;
type  ...;
var   ...;
{ procedimientos y funciones }
begin
  ...
end.
```

### Extensiones más allá de ISO 7185

**`case` con cláusula por defecto.** Como el `default` de un `switch` de C; se ejecuta cuando ninguna etiqueta coincide.

```pascal
case n of
  1: writeln('uno');
  2: writeln('dos');
  otherwise writeln('otra cosa')    { o: default ... }
end
```

`otherwise` y `default` son palabras *contextuales*, no reservadas, de modo que los programas que ya las usan como
identificadores siguen compilando. Sin cláusula por defecto, un selector que no coincide con ninguna etiqueta es el error
en ejecución P5-3, como en el estándar.

**Las rutinas `external`** llaman a funciones C del host; ver la [sección 13](#13-llamar-a-c-desde-pascal-rutinas-external).

**Expresiones constantes.** Una constante de una declaración `const`, un límite de subrango, una etiqueta de `case` y la
constante de etiqueta de una variante pueden ser una expresión de constantes: `+ - * / div mod`, `and`, `or`, `not`, los
operadores relacionales, paréntesis y las funciones `abs`, `sqr`, `odd`, `ord`, `chr`, `succ`, `pred`, `trunc` y `round`.
Un valor que no se puede calcular (una división por cero, un operando que no es constante) es el error 401.

```pascal
const n = 8;
      last = n * 2 - 1;
type  index = 0..n - 1;
      wide  = -n..n;
var   a: array [index] of integer;
```

Un subrango cuyo límite inferior empieza por `(` se lee como un enumerado; escribe `0 + (a - b)..n` en lugar de
`(a - b)..n`.

**El tipo `uint32`.** Un tipo escalar predeclarado con los valores 0 a 4294967295. Ocupa una celda y guarda el patrón de
bits de una palabra de 32 bits, así que es el tipo de los valores sin signo de la HAL (`hal_millis`, las operaciones de
bits, `hal_crc32_update`, los contadores de las interrupciones, ...). Un literal entero hasta 4294967295 tiene el tipo
`uint32` cuando supera `maxint`.

- `+ - * div mod`, `sqr`, `abs`, `succ`, `pred`, las comparaciones, `read` y `write` (con ancho de campo) funcionan sobre
  `uint32` con semántica sin signo; un desbordamiento, un resultado menor que 0 y una división por cero son errores en
  ejecución, como con `integer`.
- Un `integer` se convierte en `uint32` y al revés allí donde se asigna un valor, se pasa por valor, se compara, es
  operando, índice, límite de `for` o etiqueta de `case`. La conversión se comprueba: un `integer` negativo o un `uint32`
  mayor que `maxint` es el error en ejecución «Value out of range» (una constante se comprueba al compilar, error 203).
  Un `uint32` mezclado con un `real` se convierte en `real`.
- Un parámetro `var` exige el tipo exacto: una variable `integer` no se puede pasar a un `var x: uint32`.
- `uint32` no tiene menos unario y no puede ser el tipo de índice de un array ni el tipo base de un conjunto. Un subrango
  de `uint32` termina en `maxint` o menos, salvo `0..4294967295`, que es el propio `uint32`.
- La variable de control y los límites de un bucle `for` sobre un `uint32` deben quedar entre 0 y `maxint`.

**Los tipos enteros de ancho fijo.** Los nombres de `<stdint.h>` son identificadores predeclarados:

| Tipo | Rango | Qué es |
|------|-------|--------|
| `int8_t`, `int16_t` | -128..127, -32768..32767 | subrangos de `integer` |
| `uint8_t`, `uint16_t` | 0..255, 0..65535 | subrangos de `integer` |
| `int32_t` | `-maxint..maxint` | otro nombre de `integer` (`-2147483648` no es un entero de Pascal; véase abajo) |
| `uint32_t` | 0..4294967295 | otro nombre de `uint32` (los dos nombres siguen siendo válidos) |
| `int64_t` | -9223372036854775808..9223372036854775807 | un tipo escalar, solo con `--real64` |
| `uint64_t` | 0..18446744073709551615 | un tipo escalar, solo con `--real64` |

- Los tipos de 64 bits son opcionales como los reales de 64 bits: en el modo de 32 bits (el predeterminado) sus nombres no
  están declarados (error P5-104, con una pista para usar `--real64` y `runvm64`), el runner no enlaza ningún servicio para
  ellos y un literal entero mayor que 4294967295 es el error 203. Con `--real64` se acepta un literal entero hasta
  18446744073709551615; su tipo es el primero de `integer`, `uint32`, `int64_t`, `uint64_t` que lo contiene.
- La aritmética sigue las conversiones aritméticas habituales de C, con las comprobaciones de Pascal en lugar del
  desbordamiento cíclico. Los operandos de dos tipos enteros se convierten a un tipo común: gana el más ancho; con el mismo
  ancho gana el sin signo (`integer + uint32` es `uint32`, `int64_t + uint32` es `int64_t`, `int64_t + uint64_t` es
  `uint64_t`). Los tipos estrechos calculan como `integer`. Toda conversión se comprueba: un valor que el tipo de destino
  no puede contener es el error en ejecución «Value out of range», una constante se comprueba al compilar (error 203) y
  los `+ - * div mod` que desbordan son «Arithmetic overflow». Asignar a una variable `int8_t`, `int16_t`, `uint8_t` o
  `uint16_t` se comprueba en rango como la asignación a cualquier subrango.
- `div` trunca hacia cero y `mod` nunca es negativo (el divisor debe ser positivo), como en ISO 7185. `abs`, `sqr`, `succ`,
  `pred`, `odd`, las comparaciones, `read` y `write` (con ancho de campo) funcionan sobre todos los tipos; `trunc` y
  `round` devuelven un `integer`, y un entero de 64 bits mezclado con un `real` se convierte en `real`.
- El menos unario es un error para los tipos sin signo. `-3000000000` y `-9223372036854775808` son constantes del tipo con
  signo que las contiene (la segunda solo con `--real64`).
- `int64_t` y `uint64_t` no pueden ser la base de un subrango (error 399), el tipo de índice de un array (error 149), el
  tipo base de un conjunto (error 169), la variable de control de un `for` (error 143), el selector de un `case` (error
  144) ni un parámetro o resultado de una rutina `external` (error 399). Sí pueden ser campos, elementos de array,
  componentes de fichero, parámetros por valor y `var` y resultados de función. Un parámetro `var` exige el tipo exacto.
- `int32_t` es `integer`, así que su rango es `-maxint..maxint`: el valor -2147483648 del `int32_t` de C no existe en
  Pascal, y la aritmética de `int32_t` que llegue a él es un desbordamiento.

**Operaciones de bits.** ISO 7185 no tiene `and`/`or`/`shl` sobre enteros, así que el módulo de la HAL `hal_sys` ofrece
`hal_bit_and`, `hal_bit_or`, `hal_bit_xor`, `hal_bit_not`, `hal_bit_shl`, `hal_bit_shr`, `hal_bit_sar`, `hal_bit_rol`,
`hal_bit_ror`, `hal_bit_test`, `hal_bit_set`, `hal_bit_clear`, `hal_bit_toggle`, `hal_bit_extract`, `hal_bit_insert` y
`hal_bit_count` sobre palabras de 32 bits de tipo `uint32`.

### Opciones del compilador

Se escriben como `{$u}`, `{$i}`, `{$v-}` en un comentario antes de `program`. Una letra sola activa la opción; un signo la
selecciona explícitamente.

| Opción | Efecto |
|--------|--------|
| `u` | Las variantes de un registro ocupan celdas separadas (detecta la lectura de una variante no escrita) |
| `i` | Sigue los bloques referenciados por parámetros `var` (liberarlos, o cambiar una etiqueta mientras están referenciados, es un error) |
| `v` | Comprueba la variante activa en cada acceso a un campo (**activada por defecto**; `{$v-}` quita la comprobación) |
| `x` | Acepta la directiva `external 'módulo' ['símbolo']` |

### Cosas que se comportan distinto de lo esperado

| Intento | Qué ocurre |
|---------|------------|
| Una sección `var` después de una rutina | Error de sintaxis P5-6; el orden es `label`, `const`, `type`, `var`, rutinas |
| Una variable de tipo procedimiento | No existe; pasa la rutina como parámetro |
| `f(x)` como sentencia, siendo `f` una función | Error de compilación; asigna el resultado |
| `(n > 0) and (x[n] = 0)` con `n = 0` | Error de rango en ejecución; **no hay evaluación en cortocircuito** |
| `write(x:0)` o `x:-5` | «Width cannot be < 1» (P5-15) en ejecución |
| `'abc'` asignado a `packed array [1..5] of char` | Error de tipo P5-129; el literal debe tener exactamente 5 caracteres |
| `maxint + 1` | «Arithmetic overflow» en ejecución |
| Leer una variable `for` después del bucle | «Undefined location access» |
| `integer` y `uint32` en una expresión | El operando `integer` se convierte; un valor negativo es el error en ejecución «Value out of range» |
| `int64_t` o `uint64_t` sin `--real64` | Error P5-104, con una pista para usar `--real64` |
| Asignar un valor fuera de `int8_t`, `int16_t`, `uint8_t` o `uint16_t` | «Value out of range» en ejecución, como con cualquier subrango |
| Una variable `integer` como argumento `var` de un parámetro `uint32` | Error P5-199; un argumento `var` exige el tipo exacto |

---

## 8. Dimensionar el destino: pila, memoria, flash

En un microcontrolador la pregunta decisiva es *¿cuánta RAM y flash necesita mi programa?* `p5c` la responde al final de
cada compilación (`-q` la silencia; las mismas cifras están en `BASE.report.json`, en `vm_resources`).

| Cifra | Qué es | Cómo aplicarla |
|-------|--------|----------------|
| `VM_THREAD_STACK_SIZE >= n` | Ranuras de la pila de valores de la VM | `make -C runtime STACK_SIZE=<n>` |
| `VM_THREAD_MAX_CALL_DEPTH >= n` | Marcos de llamada | `make -C runtime CALL_DEPTH=<n>` |
| `PAS_MEM_CELLS >= n` | Celdas de memoria de Pascal ocupadas por los marcos | `make -C runtime MEM_CELLS=<n>` (o `MEM_LOG2=<n>` para una potencia de dos) |
| `PAS_MAX_FILES >= n` | Entradas de la tabla de objetos fichero (3 + una por cada variable fichero del programa principal y de las rutinas activas; los componentes fichero de las variables dinámicas vivas necesitan sus propias entradas, que la cifra no cuenta) | `make -C runtime MAX_FILES=<n>` |
| `Program image: N bytes` | La **flash** que ocupa el programa | — |

<p align="center"><img src="images/memory_cell_es.png" alt="Una celda de memoria: valor de 4 bytes más 1 byte de definido (5 bytes), u 8 más 1 (9 bytes) con --real64" width="640"></p>

Cómo se calculan las cifras:

- `stackdepth.py` recorre cada rutina por todos los caminos buscando su pila más profunda, condensa el grafo de llamadas en
  componentes fuertemente conexas y suma la necesidad del llamado a la profundidad en cada llamada. Para un **programa no
  recursivo la cifra es el pico exacto**: `tests/stackcheck.py` construye un runner con exactamente estos tamaños y
  comprueba que con una unidad menos se desborda.
- Un programa **recursivo** no tiene profundidad estática, así que el informe es `fija + por_nivel * D`, donde `D` es el
  número de llamadas recursivas anidadas en ejecución.
- Una llamada a través de un parámetro procedural se trata como posiblemente recursiva.
- El **heap** (bloques de `new`, buffers de ficheros) *no* está en `PAS_MEM_CELLS`; cada bloque ocupa `tamaño + 1` celdas
  adicionales. `runvm --stats` muestra cuántas celdas usó una ejecución.
- Una **celda de memoria ocupa 5 bytes** (un valor de 32 bits más un byte de «definido») — 9 bytes con `--real64`.
- Los temporales de una sentencia (límites de un bucle `for`, el selector de un `case`, …) se liberan al terminar la
  sentencia, de modo que un marco solo guarda los de su anidamiento de sentencias más profundo.

Los valores por defecto del runner (400 000 ranuras de pila, 100 000 marcos, 64 M celdas, 4096 ficheros) están muy por
encima de lo que tiene un microcontrolador. Un runner para un destino pequeño:

```sh
make -C runtime STACK_SIZE=64 CALL_DEPTH=32 MEM_CELLS=4096 MAX_FILES=4
```

> `MAX_FILES` importa: la tabla de ficheros es memoria estática de unos 128 bytes por entrada — 512 KiB con el valor por
> defecto de 4096.

---

## 9. Aritmética de 32 y de 64 bits

Por defecto **toda la aritmética es de 32 bits**, como la VM: los enteros son de 32 bits, los reales son flotantes IEEE de
precisión simple y una celda de memoria tiene 32 bits. La aritmética de 64 bits de Pascal-P5 (reales IEEE de doble
precisión, celdas de 64 bits) es opcional:

```sh
make -C runtime runvm64                                      # build/runtime/runvm64
python3 -m p5c programa.pas -o build/programa --real64
build/runtime/runvm64 build/programa.bin build/programa.map
```

- La cabecera de la imagen registra el ancho; `runvm` y `runvm64` **rechazan una imagen del otro ancho**.
- Con reales de 32 bits la mayor constante real es `3.4028235e38` (una mayor es el error 203) y un real tiene unas siete
  cifras significativas. `write` de un real de 32 bits sin formato fijo escribe el texto decimal más corto que se lee de
  vuelta como el mismo valor, seguido de ceros (`0.1` es `1.0000000000000e-01`); el formato fijo `x:w:f` escribe el valor
  exacto del float.
- Una operación real (`+ - * /`, `sqr`, `exp`) cuyo resultado no es finito detiene el programa con "Real argument to large".
  `trunc` y `round` devuelven `-maxint..maxint`: un real que se redondea a -2147483648 está fuera de rango, igual que en
  las operaciones enteras.
- Los ficheros tipados guardan un byte de etiqueta más 4 bytes por celda (8 con `--real64`), así que un fichero tipado de
  un ancho no puede leerlo un programa del otro.
- La aritmética entera es de 32 bits en ambos modos, con detección de desbordamiento. Lo mismo vale para `uint32`, cuyo
  valor es el patrón de 32 bits de una celda leído sin signo. Los tipos enteros de 64 bits `int64_t` y `uint64_t` solo existen
  con `--real64`: un valor viaja como una ranura de 64 bits igual que un real de 64 bits, y las celdas y los ficheros tipados
  ya tienen 8 bytes de ancho en ese modo.

---

## 10. Grupos de servicios: pagas solo por lo que usas

Las rutinas predefinidas de ISO 7185 que no forman parte del núcleo del lenguaje son servicios del runtime agrupados por
funcionalidad. Un programa necesita un grupo **solo si su código llama a alguno de sus servicios**; `p5c` escribe el
conjunto en la cabecera de la imagen y `runvm` enlaza únicamente esos grupos.

<p align="center"><img src="images/service_groups_es.png" alt="Grupos de servicios: math, real, arith, ordinal, heap, pack; realio usa text, text usa file; el núcleo siempre está presente" width="760"></p>

| Grupo | Rutinas y operaciones |
|-------|-----------------------|
| `math` | `sqrt`, `sin`, `cos`, `exp`, `ln`, `arctan` |
| `real` | el tipo `real`: `trunc`, `round`, `/`, constantes reales, `+ - *` y comparaciones de reales, `abs` y `sqr` de un real, un `uint32` o un entero de 64 bits convertido a real |
| `arith` | `abs` y `sqr` de un entero, `odd`, aritmética y comparación de `uint32`, los tipos enteros de 64 bits |
| `ordinal` | `chr`, `succ`, `pred` (con comprobación de rango) |
| `heap` | `new`, `dispose` (los bloques liberados se fusionan y se reutilizan, con comprobación de etiquetas de variante) |
| `pack` | `pack`, `unpack` |
| `file` | `reset`, `rewrite`, `get`, `put`, `eof`, la variable de buffer `f^`, ficheros tipados, ficheros estándar |
| `text` | `read`, `readln`, `write`, `writeln` (enteros, `uint32`, enteros de 64 bits, caracteres, booleanos, cadenas), `page`, `eoln` |
| `realio` | el formato de reales de `write` (`x:w:f`) y `read` de un real |

`text` usa `file`, y `realio` usa `text`. El **núcleo** (variables, marcos, comprobaciones de rango, `+ - * div mod` de
enteros, conjuntos, llamadas, rutinas `external`) está en todos los programas.

Construye un runner sin los grupos que tus programas nunca usan, para que su código y sus datos no estén en el
ejecutable:

```sh
make -C runtime PAS_GROUPS="math real realio file text"   # sin heap, sin pack/unpack, sin funciones enteras
make -C runtime PAS_GROUPS="file text"                    # solo lectura y escritura de texto
make -C runtime PAS_GROUPS=""                             # programas que no hacen ninguna entrada ni salida
```

Un runner rechaza un programa que necesita un grupo con el que no fue construido, e indica cuál (estado de salida 2):

```
runvm: prog.bin needs the service groups heap pack, which this runner was built without (rebuild it with `make -C runtime PAS_GROUPS="..."`)
```

---

## 11. El optimizador

| Nivel | Qué hace |
|-------|----------|
| `-O0` | Sin optimización |
| `-O1` | Reescrituras locales (peephole) y limpieza del flujo de control; los servicios de cada bloque básico se empaquetan en llamadas `FFI_BATCH` |
| `-O2` (por defecto) | Añade inversión de condiciones, copia de secuencias de retorno y eliminación de rutinas que nadie alcanza |

Reescrituras principales: fusión de servicios (`SLINK`+`FNEW` → `FNEWS`, …), plegado de constantes, condiciones decididas
(`while true`, `if 1 < 2`), operandos constantes dentro del servicio (`ADDK`, `MULK`, …), reducción de fuerza
(`x * x` → `SQRI`), eliminación de comprobaciones de rango redundantes, caminos rápidos para arrays y bucles `for`,
encadenamiento de saltos, eliminación de código inalcanzable, rotación de bucles, eliminación de cadenas sin uso (un
mensaje protegido por un `false` constante no ocupa flash).

**El optimizador nunca elimina una comprobación en ejecución que pudiera saltar.** Una comprobación desaparece solo cuando
su operando es una constante (o un valor de rango conocido) que la supera, y una operación se pliega solo cuando su
resultado está dentro del rango de Pascal, de modo que el desbordamiento y la división por cero se siguen informando en la
línea de la operación. Toda la suite estándar pasa en los tres niveles.

`docs/compiler.md` también lista las optimizaciones que se estudiaron **y se descartaron** (inlining, llamadas en cola,
subexpresiones comunes, …) con el motivo de cada una.

Programas de benchmark de `tests/bench/` (pasos de VM con el nivel por defecto; deterministas):

| Programa | Pasos de VM | Programa | Pasos de VM |
|----------|------------:|----------|------------:|
| `sieve` | 1 535 017 | `qsort` | 93 258 |
| `collatz` | 654 215 | `recur` | 90 404 |
| `bubble` | 451 919 | `queens` | 41 677 |
| `matmul` | 30 785 | `text` | 25 764 |
| `mandel` | 21 328 | `lists` | 8 005 |

Se ejecutan con `python3 tests/bench.py [--opt N] [--real64]`.

---

## 12. Diagnósticos y errores en ejecución

Los **errores de compilación** tienen la forma

```
fichero:línea:col: phase error [P5-N]: mensaje
<la línea de código>
    ^
hint: cómo corregirlo
```

`N` es el número de error del compilador de referencia Pascal-P5. Los errores dentro de ficheros include se informan con
el nombre del fichero include y la línea dentro de él. Un identificador mal escrito se busca de nuevo con la coincidencia
aproximada del compilador de referencia; una palabra reservada mal escrita se sustituye por la palabra a la que se parece.
Un comentario sin cerrar se informa donde se abrió.

Los **errores en ejecución** se imprimen en dos sitios:

```
*** Runtime error [N]: mensaje                        (en stdout, el formato de referencia)
fichero:línea: runtime error [P5-N]: mensaje          (en stderr, seguido de la línea de código)
```

La línea proviene del fichero `.map`. Las líneas de los errores en ejecución siguen al intérprete de referencia (por
ejemplo, una comprobación aritmética se atribuye al símbolo que termina la sentencia).

---

## 13. Llamar a C desde Pascal: rutinas `external`

Un programa Pascal puede llamar a funciones del host escritas en C **sin tocar la VM**. Cada llamada es un servicio del
runtime (`XCALL`). `external` no es ISO 7185, así que necesita `{$x+}` (los ficheros include del proyecto empiezan con él).

```pascal
program demo(output);
var r: real;
{$include 'demo.inc'}     { function hyp(a, b: real): real; external 'demo'; }
begin
  r := hyp(3.0, 4.0);
  writeln(r: 5: 1)
end.
```

Declaración:

```pascal
function  nombre(parámetros): tipo; external 'módulo' ['símbolo'];
procedure nombre(parámetros);       external 'módulo' ['símbolo'];
```

| Parámetro | Se pasa como | La función C lo lee con |
|-----------|--------------|--------------------------|
| `integer`, subrango, `char`, `boolean`, enumerado | un entero en la pila | `pas_pop_int()` |
| `uint32`, `uint32_t` | el patrón de bits de la palabra en la pila | `(uint32_t)pas_pop_int()` |
| `int8_t`, `int16_t`, `int32_t`, `uint8_t`, `uint16_t` | un entero en la pila | `pas_pop_int()` |
| `real` | un real (`pas_real_t`) | `pas_pop_real()` |
| cualquier parámetro `var` | la dirección de la variable | `pas_pop_int()`, luego `pas_ext_get_*()` / `pas_ext_put_*()` |
| puntero | la dirección | `pas_pop_int()` |

Los arrays, registros y conjuntos no pueden pasarse por valor (error 399); se pasan con `var`.

Un módulo del host en C:

```c
#include "pas_rt.h"

// function twice(x: integer): integer
static void my_twice(vm_thread_t **thread, uint32_t arg) {
    (void)arg;
    int32_t x = pas_pop_int(thread);
    pas_push_int(thread, 2 * x);
}

static const pas_ext_entry_t k_entries[] = {
    PAS_EXT_NATIVE("mymodule", "twice", my_twice),
};

void mymodule_register(void) {
    pas_ext_register(k_entries, sizeof k_entries / sizeof *k_entries);
}
```

El runner **enlaza cada rutina externa antes de ejecutar el programa**: una rutina que ningún módulo registró detiene el
programa al arrancar con un mensaje claro. Tras cada llamada comprueba que la función del host dejó la pila de la VM como
dice la declaración. Se pueden reutilizar funciones foráneas existentes de la VM (`PAS_EXT_VMFFI`) y los ficheros include
pueden generarse a partir del código C (`runtime/runvm --emit-inc strs > include/strs.inc`).

Módulos que vienen con el runner: `demo`, `ffi_print`, `vmreal`, `strs` (`trimlen`, `pos`, `compare`, `assign`, `lower`,
`upper`, `fill`) y, en el runner de la HAL, los módulos `hal_*`. Ver [`docs/external.md`](docs/external.md).

---

## 14. Acceso al hardware: la HAL

`hal_mcu/hal_mcu.h` es el **contrato de la capa de abstracción de hardware**. Un *puerto* lo implementa para una
plataforma. El adaptador `hal_mcu_ffi/` lo expone a Pascal como rutinas `external`: **25 módulos**, uno por grupo de
hardware, cada uno con su fichero include.

<p align="center"><img src="images/hal_layers_es.png" alt="Capas: programa Pascal, imagen, runner, contrato de la HAL, puertos, hardware" width="620"></p>

| Módulo | Grupo | Módulo | Grupo | Módulo | Grupo |
|--------|-------|--------|-------|--------|-------|
| `hal_gpio` | GPIO | `hal_rtc` | RTC | `hal_net` | sockets |
| `hal_uart` | UART | `hal_can` | CAN | `hal_ble` | BLE |
| `hal_spi` | SPI | `hal_rng` | RNG | `hal_bt` | Bluetooth SPP |
| `hal_i2c` | I2C | `hal_i2s` | I2S | `hal_sys` | sistema, CRC, operaciones de bits |
| `hal_adc` | ADC | `hal_usb_cdc` | USB CDC | `hal_wdt` | watchdog |
| `hal_dac` | DAC | `hal_dma` | DMA | `hal_nvm` | almacenamiento no volátil |
| `hal_pwm` | PWM | `hal_onewire` | 1-Wire | `hal_flash` | flash |
| `hal_timer` | temporizadores, retardos | `hal_counter` | contadores de pulsos | `hal_irq` | interrupciones |
| `hal_wifi` | Wi-Fi | | | | |

### Un programa Pascal que hace parpadear un LED

```pascal
program blink(output);
const
{$include 'hal_const.inc'}        { constantes de la HAL y del puerto }
  led = 2;
var
  i, st: integer;
{$include 'hal_gpio.inc'}         { declaraciones del módulo hal_gpio }
{$include 'hal_timer.inc'}
begin
  if hal_gpio_config(led, hal_gpio_output, hal_gpio_pull_none, hal_gpio_speed_default,
                     hal_gpio_drive_default, false) <> hal_ok then
    writeln('no led');
  for i := 1 to 10 do
  begin
    st := hal_gpio_toggle(led);
    hal_delay_ms(500)
  end
end.
```

```sh
make -C hal_mcu_ffi                                          # build/hal_mcu_ffi/runvm_hal (puerto dummy, Linux)
python3 -m p5c blink.pas -I hal_mcu_ffi/include -o build/blink
HAL_DUMMY_TRACE=gpio build/hal_mcu_ffi/runvm_hal --plain build/blink.bin build/blink.map
```

```
[   0.000 hal_dummy:gpio] pin 2 configured: mode 1 pull 0 level 0
[   0.000 hal_dummy:gpio] pin 2 <- 1
[   0.500 hal_dummy:gpio] pin 2 <- 0
...
```

### Cómo se convierten los tipos de C en tipos de Pascal

| En C | En Pascal |
|------|-----------|
| resultado `hal_status_t` | resultado `integer` de una función: 0 es `hal_ok`, los valores negativos son `hal_err_*` |
| valor devuelto por un puntero | un parámetro `var` después de los argumentos |
| `bool` | `boolean` |
| `uint32_t` | `uint32` (0 a 4294967295) |
| `uint8_t`, `uint16_t`, enumeraciones | `integer` |
| `uint64_t` (`hal_time_us`) | dos palabras `uint32`, primero la palabra alta |
| buffer + longitud | `var data: char; n: integer` (primer elemento de un `array of char` no empaquetado y la cuenta) |
| estructura de configuración | sus campos como argumentos separados |
| objetos que la HAL guarda en una estructura (dispositivo SPI, ADC, PWM, temporizador, …) | un **handle**: un entero desde 1 (0 nunca es válido) |
| `hal_ipv4_t` | un entero: `a·2²⁴ + b·2¹⁶ + c·2⁸ + d` |

Los nombres son los de las funciones C, en minúsculas (`HAL_GPIO_OUTPUT` es `hal_gpio_output`). Una llamada mueve como
máximo 1024 bytes.

### Los callbacks se convierten en sondeo (polling)

Pascal no puede ser llamado desde C, así que cada función de la HAL que recibe un callback está envuelta: el adaptador
registra su propio callback y el programa **sondea** lo recogido (un contador se lee y se pone a cero en una sola
llamada). Ejemplos: `hal_gpio_attach_irq(pin, edge)` y luego `hal_gpio_irq_count(pin)`; `hal_timer_start(...)` y luego
`hal_timer_fired(h)`; `hal_uart_enable_events(port)` y luego `hal_uart_events(port)`; eventos de Wi-Fi y BLE mediante
`hal_wifi_event_next` / `hal_ble_event_next`. La tabla completa está en [`docs/hal_ffi.md`](docs/hal_ffi.md).

### Puertos

| Puerto | Plataforma | Uso |
|--------|------------|-----|
| `dummy` | Linux | Ejecutar y probar programas en una computadora. UART = stdio / pty / bucle / fichero de dispositivo; NVM y flash = ficheros; RNG = `getrandom`; sockets = sockets BSD; GPIO, ADC, PWM, SPI, I2C, CAN, BLE, … se simulan y pueden controlarse desde una prueba mediante `hal_dummy.h`. |
| `example` | EX32, un chip ficticio | El modelo a copiar al escribir un puerto para un chip real; se construye en una computadora solo para demostrar que compila, enlaza y cubre toda la API. |

Reglas que sigue todo puerto: una cabecera selecciona el puerto (`hal_port_config.h`); **todo está declarado** y una función
que el chip no puede hacer devuelve `HAL_ERR_NOT_SUPPORTED`; los grupos de hardware son **independientes** (un puerto puede
construirse solo con los grupos que usa la aplicación); una función **nunca falla en silencio**. Ver
[`docs/hal_ports.md`](docs/hal_ports.md).

Variables de entorno útiles del puerto dummy:

| Variable | Significado |
|----------|-------------|
| `HAL_DUMMY_UART0` … `HAL_DUMMY_UART3` | backend de una UART: `stdio`, `pty`, `loop` o la ruta de un dispositivo (p. ej. `/dev/ttyUSB0`) |
| `HAL_DUMMY_DIR` | directorio de datos de los ficheros NVM y flash (por defecto `$HOME/.hal_dummy`) |
| `HAL_DUMMY_TRACE` | `all` o una lista de grupos (`gpio,pwm`) para trazar en stderr |
| `HAL_DUMMY_RESET` | `restart` (por defecto) vuelve a ejecutar el programa en un reset; `exit` lo termina |

Construir el runner de la HAL con otro puerto o con un subconjunto de módulos:

```sh
make -C hal_mcu_ffi PORT=example                                      # enlaza con el puerto example
make -C hal_mcu_ffi HFI_GROUPS="gpio uart timer sys"                 # registra solo estos módulos
make -C hal_mcu_ffi PORT=myport PORT_DIR=/ruta/al/puerto PORT_LIB=/ruta/a/libhal_myport.a PORT_LDLIBS="-lm"
make -C hal_mcu_ffi runner64                                          # para programas compilados con --real64
```

El adaptador solo incluye `hal_mcu.h` y nada de ningún puerto, por lo que **un puerto nuevo no necesita cambios en el
adaptador**.

---

## 15. Demo interactiva: *Adivina el número*

`run_test/` contiene una prueba real de toda la cadena: un juego de consola en Pascal que usa **únicamente la HAL** — la
UART 0 como consola, el RNG para el número secreto, el reloj de milisegundos, un pin GPIO como LED y la NVM para guardar
la mejor puntuación entre ejecuciones.

<p align="center"><img src="images/guess_flow_es.png" alt="guess.pas se compila con p5c a guess.bin, que runvm_hal carga y ejecuta en la consola" width="900"></p>

```sh
make -C run_test           # construye el runner y compila guess.pas
make -C run_test run       # jugar en la consola
make -C run_test trace     # jugar e imprimir la traza del LED (GPIO)
make -C run_test test      # un jugador automático encuentra el número por bisección y comprueba cada respuesta
```

```
=== Guess the number (HAL demo)
I picked a number from 1 to 100.
You have 7 tries. Type q to quit
Try 1/7> 50
Too high.
Try 2/7> 25
Too low. Warm! The LED is on.
Try 3/7> 30
Correct! It was 30.
```

El procedimiento paso a paso está en [`run_test/README.md`](run_test/README.md).

---

## 16. Pruebas

| Comando | Qué comprueba |
|---------|---------------|
| `python3 tests/standard.py [--real64] [--opt N] [--jobs N] [-v]` | La **suite estándar ISO 7185**: **pasan 428 de 428** (80 programas válidos producen la salida esperada; 348 programas inválidos se rechazan con exactamente los errores esperados) en todos los niveles de optimización, con reales de 32 bits y con `--real64` |
| `python3 tests/unit.py` | Pruebas unitarias de cada fase, del cargador de `runvm`, de la salida en ensamblador (reensamblada y comparada byte a byte) y de las reglas de arquitectura (el front end no importa el back end, …) |
| `python3 tests/extra.py` | Programas de regresión fuera de la suite estándar: ficheros de registros y conjuntos, reales en cada ancho, límites de `int32`, `uint32`, los tipos de `<stdint.h>` y expresiones constantes, variantes superpuestas, recursión profunda, `goto` fuera de un `with`, el optimizador, rutinas `external`, … |
| `python3 tests/bench.py` | Benchmarks con salida esperada, pasos de VM y tiempo |
| `python3 tests/stackcheck.py` | Construye la VM con **exactamente** los tamaños que informa `p5c`, ejecuta el programa y comprueba que con una unidad menos se desborda |
| `python3 tests/groups.py` | Construye un runner con exactamente los grupos de cada programa y comprueba que un runner sin un grupo rechaza los programas que lo necesitan |
| `python3 tests/abi_check.py` | Ejecuta todo en un runner que verifica el efecto sobre la pila de cada servicio contra el modelo del compilador |
| `python3 tests/fuzz.py` | Hace fuzzing del compilador: nunca debe caerse, colgarse ni informar un error sin ubicación |
| `make -C hal_mcu/port/dummy test` | El puerto HAL dummy (almacenamiento, comunicaciones, periféricos simulados, canales de bytes, cadena de resets, operaciones de bits) |
| `make -C hal_mcu/port/dummy check-independence` | Ningún grupo de hardware llama a otro grupo |
| `make -C hal_mcu/port/example check` | El puerto example compila (con `-Werror`) y define todas las funciones del contrato |
| `make -C hal_mcu_ffi test` | Cada grupo de la HAL desde Pascal, en compilaciones de 32 y de 64 bits |
| `make -C hal_mcu_ffi check-inc` / `check-ports` | Los ficheros include versionados están al día; el adaptador enlaza con los puertos dummy y example |
| `make -C run_test test` | El juego interactivo, jugado por un script |

Los programas de referencia de la distribución de Pascal-P5 (`basics`, `drystone`, `fbench`, `hello`, `match`, `pascals`,
`prime`, `qsort`, `roman`, `startrek`) producen la misma salida que sus ficheros de referencia, y el compilador de
referencia `pcom.pas` se compila con `p5c` y, ejecutado en la VM, compila varios programas **y a sí mismo** con 0 errores.

---

## 17. Estructura del repositorio

| Directorio | Contenido |
|------------|-----------|
| `p5c/` | El compilador, un fichero por fase |
| `stack_vm/` | La máquina virtual (**sin modificar**) con su ensamblador/desensamblador y documentación |
| `ffi_pascal/` | El runtime de Pascal: el núcleo, los grupos de servicios, el registro de funciones del host `external` (`ffi_abi.h` es el contrato) |
| `runtime/` | `runvm.c` (cargador de imágenes y runner) y su `Makefile` |
| `include/` | Ficheros include con declaraciones de funciones del host (`demo.inc`, `strs.inc`, `vmreal.inc`) |
| `hal_mcu/` | `hal_mcu.h` (el contrato de la HAL), su plantilla de configuración y los puertos (`port/dummy`, `port/example`) |
| `hal_mcu_ffi/` | La HAL como rutinas `external` de Pascal: un módulo por grupo de hardware, ficheros include, pruebas |
| `run_test/` | El juego interactivo *Adivina el número* sobre el puerto dummy |
| `standard_tests/` | La suite estándar ISO 7185 (programas válidos con `.cmp`/`.inp`; inválidos con `.ecp`) |
| `tests/` | Arneses de prueba, benchmarks (`bench/`), programas de regresión (`extra/`), programas de dimensionado de pila (`stack/`) |
| `docs/` | Documentación técnica (ver abajo) |
| `images/` | Diagramas que usan los README (PNG, con su fuente SVG editable), en inglés y en español |
| `manual/` | El manual completo, en PDF, en inglés y en español |
| `.clang-format` | Estilo de las fuentes C |
| `build/` | Lo crea `make`; todo resultado de construcción va aquí |

---

## 18. Documentación

| Documento | Contenido |
|-----------|-----------|
| [`manual/Manual p5c Pascal para microcontroladores.pdf`](manual/Manual%20p5c%20Pascal%20para%20microcontroladores.pdf) | **Manual de referencia y guía de programación** (español): instalación, línea de comandos, el dialecto, memoria y dimensionado del runner, el optimizador, acceso al hardware, patrones de programación para microcontroladores |
| [`manual/p5c Pascal for Microcontrollers Manual.pdf`](manual/p5c%20Pascal%20for%20Microcontrollers%20Manual.pdf) | El mismo manual en inglés (102 páginas) |
| [`docs/compiler.md`](docs/compiler.md) | Arquitectura del compilador, modelo de memoria, recursos de la VM, salida en ensamblador, opciones, optimizador |
| [`docs/runtime-abi.md`](docs/runtime-abi.md) | La ABI en ejecución: cada servicio, su efecto sobre la pila y las trampas |
| [`docs/groups.md`](docs/groups.md) | Grupos de servicios del runtime |
| [`docs/external.md`](docs/external.md) | Rutinas `external` y módulos del host |
| [`docs/hal_ports.md`](docs/hal_ports.md) | Reglas de los puertos de la HAL y cómo escribir uno |
| [`docs/hal_ffi.md`](docs/hal_ffi.md) | La HAL desde Pascal: correspondencia de tipos, sondeo, módulos |
| [`docs/testing.md`](docs/testing.md) | Cada arnés de pruebas, resultados y limitaciones conocidas |
| [`docs/vm-findings.md`](docs/vm-findings.md) | Comportamientos de la VM de pila que el compilador rodea |

---

## 19. Limitaciones conocidas

- Conjuntos de más de 256 miembros.
- Un `goto` fuera de una rutina en medio de una expresión de conjuntos mantiene reservados los conjuntos temporales de esa
  expresión hasta que termina el programa.
- Las partes variantes anidadas se disponen una tras otra en lugar de superponerse.
- `uint32` no tiene menos unario, no puede indexar un array ni ser el tipo base de un conjunto, y un bucle `for` sobre él
  necesita límites entre 0 y `maxint`; lo mismo vale para `int64_t` y `uint64_t`, que además no pueden ser base de un subrango,
  selector de `case` ni parámetro de una rutina `external`. Un valor de 64 bits de la HAL (`hal_time_us`) son dos palabras `uint32`.
- El intérprete de referencia `pint.pas` no se ejecuta en esta VM: guarda los valores como bytes mediante registros con
  variantes, mientras que una celda de este modelo de memoria contiene un valor completo.
- Los datos de Pascal viven en la memoria del runtime (una celda ocupa 5 bytes), porque la VM solo tiene 128 globales y no
  comprueba desbordamientos. La VM se usa únicamente para el control de flujo.
- ISO 7185 no tiene cadenas de longitud variable y `p5c` no tiene arrays conformantes; en su lugar se usan
  `packed array of char` de tamaño fijo (ver el juego de `run_test/`).

La lista completa, con sus motivos, está en [`docs/testing.md`](docs/testing.md).

---

## 20. Contribuir y estilo de código

- Las **fuentes C** siguen el `.clang-format` de la raíz (4 espacios, llaves pegadas): ejecuta `clang-format -i` sobre
  cada fichero C que cambies.
- **No modifiques `stack_vm/`.** Si falta una funcionalidad, impleméntala como servicio del runtime, rutina `external` o
  característica de biblioteca, en ese orden de preferencia.
- Un cambio debe mantener toda la suite estándar pasando en todos los niveles de optimización y en ambos anchos de
  aritmética (`python3 tests/standard.py`, con y sin `--real64`), y los demás arneses de la
  [sección 16](#16-pruebas).
- Las reglas de arquitectura las hace cumplir `tests/unit.py`: el lexer y la expansión de include solo necesitan los
  diagnósticos; el front end no importa el back end; el optimizador, el empaquetador, el generador de código, el escritor de
  ensamblador, el verificador y el análisis de pila solo conocen el IR; únicamente el driver conecta las fases.

---

## 21. Licencia y autor

Copyright © Emiliano Augusto Gonzalez (Emiliano Gonzalez — LU3VEA).

La máquina virtual de pila incluida en `stack_vm/` se distribuye bajo la **licencia MIT**; ver
[`stack_vm/LICENSE`](stack_vm/LICENSE).

---

<div align="center">

**[↑ Volver arriba](#pascal-p5_stack_vm)** · **[Read in English](README.md)**

</div>
