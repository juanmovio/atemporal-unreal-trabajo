# ATEMPORAL · Unreal · Trabajo (entrevista)

Proyecto editable de Unreal Engine 5.6 de la etapa **Trabajo (entrevista)**. Trae solo lo que usa esta etapa (la etapa Familia está en su propio repo: `atemporal-unreal-familia`).

## Cómo trabajar (GitHub Desktop)

1. **Clonar** (una sola vez): en GitHub Desktop, *File → Clone repository* → pestaña *URL* → pegar `https://github.com/juanmovio/atemporal-unreal-trabajo` → elegir carpeta.
2. **Antes de empezar a trabajar**: *Fetch origin* → *Pull origin*, para tener lo último de todos.
3. **Después de cambiar algo**: escribir un resumen abajo a la izquierda → *Commit to main* → *Push origin*.
4. Avisen en el grupo qué archivo están tocando, para no pisarse.

## Unreal

- Versión: **Unreal Engine 5.6**. Abrir `ATEMPORAL_Entrevista.uproject` (abre directo en el mapa `/Game/ATEMPORAL/V2/Mapas/L_Trabajo_V2`).
- Los archivos de Unreal (`.uasset`, `.umap`) se guardan con **Git LFS** (GitHub Desktop lo maneja solo).
- **Cerrar Unreal antes de hacer Pull.**
- Los mapas y assets no se pueden mezclar si dos personas los cambian a la vez: **avisen antes de tocar un mapa** (`.umap`) y suban el cambio apenas terminen.
- La lógica está en C++ (`Source/ATEMPORAL_Entrevista`) y ya viene compilada para el editor. Si se cambia el código hay que compilar (Visual Studio 2022) antes de abrir.
