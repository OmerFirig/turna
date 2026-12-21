# Turna

Kâğıt bir turnayı tepelerin ve gölün üzerinde uçurduğun, C ile yazılmış 2D bir oyun.

Tek kaynak dosyası var: `turna.c`. Hazır görsel, yazı tipi veya ses dosyası kullanmaz. Manzara, harfler ve müzik çalışma sırasında kodla üretilir.

## Derleme

Gerekenler: GCC, SDL3 ve OpenGL 3.3 destekleyen bir ekran kartı.

Arch Linux ve türevlerinde bağımlılıklar:

```sh
sudo pacman -S --needed gcc sdl3 libglvnd
```

Derle ve çalıştır:

```sh
gcc -O2 -std=gnu17 turna.c -o turna -lSDL3 -lGL -lm
./turna
```

Yalnızca Linux'ta denendi.

## Kontroller

| Tuş | İşlev |
| --- | --- |
| `Boşluk`, `↓` veya sol tık | Basılı tut: dal. Bırak: süzül |
| `P` / `Esc` | Duraklat |
| `R` | Yeniden başla |
| `M` | Sesi aç / kapat |
| `F` | Tam ekran |
| `Q` | Çık (oyun duraklatılmışken) |

## Nasıl oynanır

- Yokuş aşağı dalıp yokuş yukarı bırakarak hız kazan.
- Işığın sürekli azalır, yavaş uçarken daha hızlı söner. Işık bitince oyun biter.
- Fenerler ışığını tazeler, mor gölgeler ışığını çalar.
- Yokuş aşağı temiz inişler puan çarpanını artırır (en fazla x8). Sert iniş çarpanı sıfırlar.
- Her 420 metrede bir torii kapısı vardır. Altından geçmek ek ışık ve puan verir.
- Her kapıdan sonra sahne değişir: alacakaranlık, kutup gecesi, şafak, altın saat, kızıl ay.

En yüksek skor `~/.local/share/turna/turna/rekor.txt` dosyasında tutulur.
