#include "abc80files.h"

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QString>
#include <QStringDecoder>

#include <cstdio>

extern "C" {
#include "trace.h"
}

#define FILETRACE(...)                                                         \
  do {                                                                         \
    if (tracing(TRACE_PR))                                                     \
      fprintf(tracef, __VA_ARGS__);                                            \
  } while (0)

/*
 * ---------------------------------------------------------------
 * File names
 *
 * ABC80 uses the Swedish 7-bit variant of ASCII, where the codes for
 * @ [ \ ] ^ are printed as É Ä Ö Å Ü. Names are upper case, at most
 * 8 + 3 characters. On the host we use lower case names with the
 * real Swedish letters, so the ABC80 name "SM\RG]S .BAS" is the host
 * file "smörgås.bas".
 * ---------------------------------------------------------------
 */

static const char16_t abcToHost[32] = {
    u'é', u'a', u'b', u'c', u'd', u'e', u'f', u'g', u'h', u'i', u'j',
    u'k', u'l', u'm', u'n', u'o', u'p', u'q', u'r', u's', u't', u'u',
    u'v', u'w', u'x', u'y', u'z', u'ä', u'ö', u'å', u'ü', u'_'};

/* Host character to ABC80 character, or 0 if not representable. */
static char hostToAbc(QChar ch) {
  ch = ch.toUpper();
  ushort u = ch.unicode();
  if ((u >= '0' && u <= '9') || u == '_' || (u >= 'A' && u <= 'Z'))
    return static_cast<char>(u);
  switch (u) {
  case 0x00C9:
    return '@'; /* É */
  case 0x00C4:
    return '['; /* Ä */
  case 0x00D6:
    return '\\'; /* Ö */
  case 0x00C5:
    return ']'; /* Å */
  case 0x00DC:
    return '^'; /* Ü */
  default:
    return 0;
  }
}

/* ABC80 11-character name to host file name. */
static QString abcToHostName(const uint8_t abcname[11]) {
  QString name;
  for (int i = 0; i < 11; i++) {
    uint8_t c = abcname[i] & 0x7f;
    if (i == 8) {
      bool hasExt =
          abcname[8] != ' ' || abcname[9] != ' ' || abcname[10] != ' ';
      if (!hasExt)
        break;
      name += QLatin1Char('.');
    }
    if (c == ' ')
      continue;
    if (c >= '0' && c <= '9')
      name += QLatin1Char(static_cast<char>(c));
    else if (c >= '@' && c <= '_')
      name += QChar(abcToHost[c - '@']);
    else if (c >= 'a' && c <= 'z')
      name += QChar(abcToHost[c - 'a' + 1]);
    else
      name += QLatin1Char('_');
  }
  return name;
}

/*
 * Host file name to ABC80 11-character name. Returns false if the
 * name cannot be represented (too long, or characters outside the
 * ABC80 set).
 */
static bool hostToAbcName(const QString &host, uint8_t abcname[11]) {
  std::memset(abcname, ' ', 11);
  int dot = host.lastIndexOf(QLatin1Char('.'));
  QString base = dot < 0 ? host : host.left(dot);
  QString ext = dot < 0 ? QString() : host.mid(dot + 1);

  if (base.isEmpty() || base.size() > 8 || ext.size() > 3)
    return false;
  for (int i = 0; i < base.size(); i++) {
    char c = hostToAbc(base.at(i));
    if (!c)
      return false;
    abcname[i] = static_cast<uint8_t>(c);
  }
  for (int i = 0; i < ext.size(); i++) {
    char c = hostToAbc(ext.at(i));
    if (!c)
      return false;
    abcname[8 + i] = static_cast<uint8_t>(c);
  }
  return true;
}

static QString abcNameForDisplay(const uint8_t abcname[11]) {
  QString s;
  for (int i = 0; i < 11; i++) {
    if (i == 8)
      s += QLatin1Char('.');
    s += QLatin1Char(static_cast<char>(abcname[i]));
  }
  return s;
}

/*
 * ---------------------------------------------------------------
 * Directory
 * ---------------------------------------------------------------
 */

static QDir s_dir = QDir::current();
static QByteArray s_dirPath;

int abcfiles_set_directory(const char *path) {
  QDir d(QString::fromUtf8(path));
  if (!d.exists())
    return 1;
  s_dir = d;
  return 0;
}

const char *abcfiles_directory(void) {
  s_dirPath = s_dir.absolutePath().toUtf8();
  return s_dirPath.constData();
}

/*
 * Find an existing host file for an ABC80 name. First try the exact
 * host spelling, then any file in the directory whose ABC80 name is
 * the same (which makes the lookup case insensitive).
 */
static QString findHostFile(const uint8_t abcname[11]) {
  QString direct = abcToHostName(abcname);
  if (s_dir.exists(direct))
    return direct;

  for (const QString &entry : s_dir.entryList(QDir::Files)) {
    uint8_t candidate[11];
    if (hostToAbcName(entry, candidate) &&
        std::memcmp(candidate, abcname, 11) == 0)
      return entry;
  }
  return QString();
}

/*
 * ---------------------------------------------------------------
 * Conversion between host files and ABC80 block format
 *
 * A text file on the ABC80 is a sequence of 253-byte blocks, each
 * holding CR-terminated lines followed by ETX and zero fill. The
 * file ends with a block of six zero bytes and ETX. Anything else
 * (a tokenized BASIC program from SAVE, for instance) is a binary
 * file and is stored as is.
 * ---------------------------------------------------------------
 */

static const char ETX = 0x03;

/*
 * Is this host file a text file (to be converted), or already an ABC80
 * file? Tokenized programs and block-format files always contain NUL
 * bytes and/or ETX; ordinary text never does. Bytes with the high bit
 * set are allowed in text, since Swedish letters in UTF-8 or Latin-1
 * are common in downloaded listings.
 */
static bool looksLikeHostText(const QByteArray &data) {
  if (data.isEmpty())
    return true;
  unsigned char first = static_cast<unsigned char>(data.at(0));
  if (first == 0x82 || first == 0x83)
    return false; /* Tokenized BASIC program */
  for (char c : data)
    if (c == 0 || c == ETX)
      return false;
  return true;
}

/*
 * ABC80 text uses the Swedish 7-bit variant of ASCII: the codes for
 * @ [ \ ] ^ ` { | } ~ are printed as É Ä Ö Å Ü é ä ö å ü. Host text is
 * UTF-8 (or Latin-1 if it is not valid UTF-8) with the real letters.
 */
static QString decodeHostText(const QByteArray &data) {
  QByteArray d = data;
  if (d.startsWith("\xEF\xBB\xBF"))
    d.remove(0, 3); /* UTF-8 byte order mark */
  auto decoder =
      QStringDecoder(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
  QString text = decoder.decode(d);
  if (decoder.hasError())
    text = QString::fromLatin1(d);
  return text;
}

static QByteArray textToAbc(const QString &text) {
  QByteArray out;
  out.reserve(text.size());
  for (QChar ch : text) {
    ushort u = ch.unicode();
    char c;
    switch (u) {
    case 0x00C9:
      c = '@';
      break; /* É */
    case 0x00C4:
      c = '[';
      break; /* Ä */
    case 0x00D6:
      c = '\\';
      break; /* Ö */
    case 0x00C5:
      c = ']';
      break; /* Å */
    case 0x00DC:
      c = '^';
      break; /* Ü */
    case 0x00E9:
      c = '`';
      break; /* é */
    case 0x00E4:
      c = '{';
      break; /* ä */
    case 0x00F6:
      c = '|';
      break; /* ö */
    case 0x00E5:
      c = '}';
      break; /* å */
    case 0x00FC:
      c = '~';
      break; /* ü */
    default:
      c = u < 0x80 ? static_cast<char>(u) : '?';
      break;
    }
    out += c;
  }
  return out;
}

static QByteArray abcToHostText(const QByteArray &abc) {
  QString text;
  text.reserve(abc.size());
  for (char c : abc) {
    switch (c) {
    case '@':
      text += QChar(0x00C9);
      break;
    case '[':
      text += QChar(0x00C4);
      break;
    case '\\':
      text += QChar(0x00D6);
      break;
    case ']':
      text += QChar(0x00C5);
      break;
    case '^':
      text += QChar(0x00DC);
      break;
    case '`':
      text += QChar(0x00E9);
      break;
    case '{':
      text += QChar(0x00E4);
      break;
    case '|':
      text += QChar(0x00F6);
      break;
    case '}':
      text += QChar(0x00E5);
      break;
    case '~':
      text += QChar(0x00FC);
      break;
    default:
      text += QLatin1Char(c);
      break;
    }
  }
  return text.toUtf8();
}

static QByteArray textToBlocks(const QByteArray &hostText) {
  /* Accept LF, CR LF and bare CR line endings; ABC80 uses CR. */
  QByteArray src = textToAbc(decodeHostText(hostText));
  src.replace("\r\n", "\n");
  src.replace('\r', '\n');
  src.replace('\n', '\r');

  QByteArray out;
  int pos = 0;
  while (pos < src.size()) {
    int n = qMin(ABC_BLOCK_SIZE - 1, src.size() - pos);
    QByteArray block = src.mid(pos, n);
    block += ETX;
    block.append(ABC_BLOCK_SIZE - block.size(), '\0');
    out += block;
    pos += n;
  }
  QByteArray eof(ABC_BLOCK_SIZE, '\0');
  eof[6] = ETX;
  out += eof;
  return out;
}

static QByteArray padToBlocks(QByteArray data) {
  int rem = data.size() % ABC_BLOCK_SIZE;
  if (rem)
    data.append(ABC_BLOCK_SIZE - rem, '\0');
  return data;
}

/*
 * If the blocks written by the ROM form a text file, return it as
 * host text (LF line endings) and set ok; otherwise clear ok.
 */
static QByteArray blocksToText(const QByteArray &blocks, bool *ok) {
  QByteArray text;
  *ok = false;
  for (int pos = 0; pos + ABC_BLOCK_SIZE <= blocks.size();
       pos += ABC_BLOCK_SIZE) {
    const char *b = blocks.constData() + pos;
    if (b[0] == '\0') {
      /* End-of-file block: six zero bytes and ETX */
      *ok = true;
      text.replace('\r', '\n');
      return abcToHostText(text);
    }
    int etx = -1;
    for (int i = 0; i < ABC_BLOCK_SIZE; i++) {
      unsigned char c = static_cast<unsigned char>(b[i]);
      if (c == ETX) {
        etx = i;
        break;
      }
      if (c == 0 || (c & 0x80))
        return QByteArray();
    }
    if (etx < 0)
      return QByteArray();
    text += QByteArray(b, etx);
  }
  /* No end-of-file block; accept it anyway if everything was text. */
  *ok = !blocks.isEmpty();
  text.replace('\r', '\n');
  return abcToHostText(text);
}

/*
 * ---------------------------------------------------------------
 * UNX: files
 * ---------------------------------------------------------------
 */

struct OpenFile {
  bool open = false;
  bool writing = false;
  QString hostName;
  QByteArray blocks; /* Whole file in ABC block format */
  int readPos = 0;
};

static OpenFile s_files[ABC_MAX_FILES];

static OpenFile *slot(int fileno) {
  if (fileno < 0 || fileno >= ABC_MAX_FILES)
    fileno = 0;
  return &s_files[fileno];
}

int unxfile_open(int fileno, const uint8_t abcname[11]) {
  OpenFile *f = slot(fileno);
  unxfile_close(fileno);

  QString host = findHostFile(abcname);
  if (host.isEmpty() && std::memcmp(abcname + 8, "BAC", 3) == 0) {
    /* LOAD defaults to .BAC; fall back to a text listing. */
    uint8_t alt[11];
    std::memcpy(alt, abcname, 11);
    std::memcpy(alt + 8, "BAS", 3);
    host = findHostFile(alt);
  }
  FILETRACE("FILE: open #%d \"%s\" -> %s\n", fileno,
            qPrintable(abcNameForDisplay(abcname)),
            host.isEmpty() ? "not found" : qPrintable(s_dir.filePath(host)));
  if (host.isEmpty())
    return 1;

  QFile file(s_dir.filePath(host));
  if (!file.open(QIODevice::ReadOnly)) {
    std::fprintf(stderr, "UNX: can't read %s\n", qPrintable(file.fileName()));
    return 1;
  }
  QByteArray data = file.readAll();

  f->open = true;
  f->writing = false;
  f->hostName = host;
  f->readPos = 0;
  f->blocks = looksLikeHostText(data) ? textToBlocks(data) : padToBlocks(data);
  FILETRACE("FILE: #%d %lld bytes, %s, %d blocks\n", fileno,
            (long long)data.size(), looksLikeHostText(data) ? "text" : "binary",
            (int)(f->blocks.size() / ABC_BLOCK_SIZE));
  return 0;
}

int unxfile_prepare(int fileno, const uint8_t abcname[11]) {
  OpenFile *f = slot(fileno);
  unxfile_close(fileno);

  /* Overwrite an existing file under its host spelling, else create
     a new one with the canonical lower case name. */
  QString host = findHostFile(abcname);
  if (host.isEmpty())
    host = abcToHostName(abcname);

  FILETRACE("FILE: prepare #%d \"%s\" -> %s\n", fileno,
            qPrintable(abcNameForDisplay(abcname)),
            qPrintable(s_dir.filePath(host)));
  QFile file(s_dir.filePath(host));
  if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
    std::fprintf(stderr, "UNX: can't write %s\n", qPrintable(file.fileName()));
    return 1;
  }
  file.close();

  f->open = true;
  f->writing = true;
  f->hostName = host;
  f->blocks.clear();
  return 0;
}

void unxfile_close(int fileno) {
  OpenFile *f = slot(fileno);
  if (!f->open)
    return;
  FILETRACE("FILE: close #%d %s\n", fileno, qPrintable(f->hostName));

  if (f->writing) {
    QByteArray out = f->blocks;
    bool isText = false;
    if (!f->hostName.endsWith(QLatin1String(".bac"), Qt::CaseInsensitive)) {
      QByteArray text = blocksToText(f->blocks, &isText);
      if (isText)
        out = text;
    }
    QFile file(s_dir.filePath(f->hostName));
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate) ||
        file.write(out) != out.size()) {
      std::fprintf(stderr, "UNX: error writing %s\n",
                   qPrintable(file.fileName()));
    }
  }
  f->open = false;
  f->blocks.clear();
  f->hostName.clear();
}

void unxfile_read_block(int fileno, uint8_t *block) {
  OpenFile *f = slot(fileno);
  if (f->open && !f->writing &&
      f->readPos + ABC_BLOCK_SIZE <= f->blocks.size()) {
    std::memcpy(block, f->blocks.constData() + f->readPos, ABC_BLOCK_SIZE);
    FILETRACE("FILE: read #%d block %d: %02x %02x %02x %02x %02x %02x %02x "
              "%02x ...\n",
              fileno, f->readPos / ABC_BLOCK_SIZE, block[0], block[1], block[2],
              block[3], block[4], block[5], block[6], block[7]);
    f->readPos += ABC_BLOCK_SIZE;
  } else {
    FILETRACE("FILE: read #%d past end (open=%d writing=%d)\n", fileno, f->open,
              f->writing);
    /* Past the end, or not readable: hand out an end-of-file block */
    std::memset(block, 0, ABC_BLOCK_SIZE);
    block[6] = ETX;
  }
}

void unxfile_write_block(int fileno, const uint8_t *block) {
  OpenFile *f = slot(fileno);
  if (f->open && f->writing) {
    FILETRACE("FILE: write #%d block %d\n", fileno,
              (int)(f->blocks.size() / ABC_BLOCK_SIZE));
    f->blocks.append(reinterpret_cast<const char *>(block), ABC_BLOCK_SIZE);
  }
}

/*
 * ---------------------------------------------------------------
 * LIB: directory listing
 * ---------------------------------------------------------------
 */

static QByteArray s_listing;
static int s_listingPos = -1;

int libdir_open(void) {
  s_listing.clear();
  for (const QString &entry :
       s_dir.entryList(QDir::Files, QDir::Name | QDir::IgnoreCase)) {
    uint8_t abcname[11];
    if (!hostToAbcName(entry, abcname))
      continue; /* Not reachable from the ABC80, skip */
    qint64 size = QFileInfo(s_dir.filePath(entry)).size();
    QString line =
        QStringLiteral("%1 %2").arg(abcNameForDisplay(abcname)).arg(size, 8);
    s_listing += line.toLatin1();
    s_listing += '\r';
  }
  s_listing += ETX;
  s_listingPos = 0;
  return 0;
}

void libdir_close(void) {
  s_listingPos = -1;
  s_listing.clear();
}

int libdir_getchar(void) {
  if (s_listingPos < 0 || s_listingPos >= s_listing.size())
    return ETX;
  return static_cast<unsigned char>(s_listing.at(s_listingPos++));
}
