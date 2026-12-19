# Maintainer: skid <skid@localhost>
pkgname=msedge+
pkgver=1.0.0
pkgrel=7
pkgdesc="MSEdge+ - experimental native C++17 browser reconstruction with ChakraCore"
arch=('x86_64')
license=('MIT')
depends=('glibc' 'gcc-libs' 'curl' 'libpng' 'libjpeg-turbo' 'libwebp' 'gtk3'
         'fontconfig' 'harfbuzz' 'freetype2' 'ttf-dejavu')
makedepends=('cmake' 'ninja' 'gcc' 'pkgconf')
optdepends=('bubblewrap: isolated static HTML rendering')
_chakraver=1.11.24
source=(
  "chakracore-$_chakraver-linux-x64.tar.gz::https://chakra-core.shortdev.de/releases/v${_chakraver}/cc_linux_x64_1_11_24.tar.gz"
)
sha256sums=('939283618139D6C4223842D79C176C3691296BCE5368D54CB9805616A94EB605')

build() {
  rm -rf "$startdir/build-pkg"
  cmake -S "$startdir" -B "$startdir/build-pkg" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX=/usr \
    -DEDGEHTML_CHAKRA_ROOT="$srcdir/ChakraCoreFiles"
  cmake --build "$startdir/build-pkg"
}

check() {
  ctest --test-dir "$startdir/build-pkg" --output-on-failure
}

package() {
  DESTDIR="$pkgdir" cmake --install "$startdir/build-pkg"
}
