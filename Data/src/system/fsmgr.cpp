// Virtual file system (FSMgr): assigns like data:, save:, loose overrides and case-insensitive lookup.
#include <cstring>
#include <cstdarg>
#include <cinttypes>

#if defined(WIN32) && !defined(__WINE__)

#include <windows.h>

#else

#include <sys/types.h>
#include <sys/stat.h>
#include <dirent.h>
#include <unistd.h>
#endif

#include "fsmgr.h"
#include "common/utils.h"


namespace FSMgr
{
#if defined(WIN32) && !defined(__WINE__)
const static std::string FSD("\\");
#else
const static std::string FSD("/");
#endif

static iDir directories("", "");

iNode::iNode(const std::string &_name, const std::string &filepath)
{
    name = _name;
    path = filepath;
}

int iNode::getType()
{
    return type;
}

std::string iNode::getPath() const
{
    return path;
}

std::string iNode::getName() const
{
    return name;
}

std::string iNode::getVPath() const
{
    if (parent != nullptr)
        return parent->getVPath() + FSD + name;
    else
        return name;
}

iFile::iFile(const std::string &_name, const std::string &filepath):
    iNode(_name, filepath)
{
    type = NTYPE_FILE;
}


iDir::iDir(const std::string &_name, const std::string &filepath):
    iNode(_name, filepath)
{
    type = NTYPE_DIR;
}

iDir *iDir::GetRoot()
{
    return &directories;
}

void iDir::addNode(iNodePtr nw)
{
    nw->parent = this;
    nodes.push_back(std::move(nw));
}

iNode *iDir::getNode(const std::string &n)
{
    if ( n == "." )
        return this;
    else if ( n == ".." )
        return parent;
    else
    {
        for (const auto &i : nodes)
        {
            if ( !StriCmp(n, i->name) )
                return i.get();
        }
    }

    return nullptr;
}

void iDir::flush()
{
    nodes.clear();
}


void iDir::_dumpdir()
{
    std::string pth = getVPath();
    printf("%s \t(%s)\n", pth.c_str(), getPath().c_str());

    for (const iNodePtr &node : nodes)
    {
        if ( node->getType() == NTYPE_FILE )
            printf("%s%s%s \t(%s)\n", pth.c_str(), FSD.c_str(), node->getName().c_str(), node->getPath().c_str());
    }

    for (const iNodePtr &node : nodes)
    {
        if ( node->getType() == NTYPE_DIR )
            static_cast<iDir *>(node.get())->_dumpdir();
    }
}


// A case-sensitive disk can hold "Scripts" and "SCRIPTS" side by side (game data copied
// over the repository folders): the game sees them as one folder.
void iDir::_addScannedDir(std::unique_ptr<iDir> sub)
{
    iNode *old = getNode(sub->name);
    if (old && old->getType() == NTYPE_DIR)
        static_cast<iDir *>(old)->Override(sub.get());
    else
        addNode(std::move(sub));
}

#if defined(WIN32) && !defined(__WINE__)
bool iDir::_scanDir(const std::string &diskPath)
{
    WIN32_FIND_DATA fdata;
    HANDLE hf = FindFirstFile((diskPath + "\\*").c_str(), &fdata);
    if (hf == INVALID_HANDLE_VALUE)
        return false;

    const std::string prefix = diskPath + "\\";

    do
    {
        const std::string entry = fdata.cFileName;
        if ( entry == "." || entry == ".." )
            continue;

        if (fdata.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        {
            auto sub = std::make_unique<iDir>(entry, prefix + entry);
            if (sub->_scanDir(prefix + entry))
                _addScannedDir(std::move(sub));
        }
        else
            addNode(std::make_unique<iFile>(entry, prefix + entry));
    }
    while ( FindNextFile(hf, &fdata) != 0);

    FindClose(hf);

    return true;
}
#else
bool iDir::_scanDir(const std::string &diskPath)
{
    DIR *dr = opendir(diskPath.c_str());
    if (!dr)
        return false;

    const std::string prefix = diskPath + "/";

    for (dirent *ent = readdir(dr); ent; ent = readdir(dr))
    {
        const std::string entry = ent->d_name;
        if ( entry == "." || entry == ".." )
            continue;

        if (ent->d_type == DT_REG)
            addNode(std::make_unique<iFile>(entry, prefix + entry));
        else if (ent->d_type == DT_DIR)
        {
            auto sub = std::make_unique<iDir>(entry, prefix + entry);
            if (sub->_scanDir(prefix + entry))
                _addScannedDir(std::move(sub));
        }
    }

    closedir(dr);

    return true;
}
#endif // WIN32


void iDir::setBaseDir(const std::string &_path)
{
    std::string tmp = _path;

    if (!tmp.empty() && (tmp.back() == '\\' || tmp.back() == '/') )
        tmp.pop_back();

    if (tmp.empty())
        tmp = ".";

    directories.flush();

    if (directories._scanDir(tmp))
        directories.path = tmp;
}

iNodePtr iDir::_createNodeFromPath(const std::string &diskPath)
{
    auto scannedDir = [](const std::string &name, const std::string &path) -> iNodePtr
    {
        auto dir = std::make_unique<iDir>(name, path);
        if (!dir->_scanDir(path))
            return nullptr;
        return dir;
    };

    std::string tmp = diskPath;
    if (!tmp.empty() && (tmp.back() == '\\' || tmp.back() == '/') )
        tmp.pop_back();

    if (tmp.empty())
        tmp = ".";

    std::string tmpName = tmp;

    size_t ps = tmpName.find_last_of("\\/");

    if (ps != std::string::npos)
        tmpName = tmpName.substr(ps + 1);

#if defined(WIN32) && !defined(__WINE__)
    DWORD attr = GetFileAttributes(diskPath.c_str());
    if ( attr != INVALID_FILE_ATTRIBUTES)
    {
        if ( attr & FILE_ATTRIBUTE_DIRECTORY )
            return scannedDir(tmpName, tmp);
        else
            return std::make_unique<iFile>(tmpName, tmp);
    }
#else
    struct stat attr;

    if ( stat(diskPath.c_str(), &attr) == 0)
    {
        if ( S_ISDIR(attr.st_mode) )
            return scannedDir(tmpName, tmp);
        else if ( S_ISREG(attr.st_mode) )
            return std::make_unique<iFile>(tmpName, tmp);
    }
#endif // WIN32

    return nullptr;
}


bool iDir::replacePath(const std::string &path, const std::string &diskPath)
{
    std::string leaved;
    iNode *oldNode = directories._parseNodePath(path, &leaved);

    if (!oldNode || !leaved.empty())
        return false;

    if (oldNode->parent == nullptr) //It's root node, we can't replace it
        return false;

    iNodePtr newNode = _createNodeFromPath(diskPath);

    if (!newNode)
        return false;

    iDir *upNode = oldNode->parent;

    for (iNodePtr &node : upNode->nodes)
    {
        if ( node.get() == oldNode )
        {
            newNode->name = oldNode->name;
            newNode->parent = upNode;
            node = std::move(newNode);
            return true;
        }
    }

    return false;
}

// Forgets a node of the tree; the file on the disk isn't touched.
bool iDir::_removeNode(iNode *node)
{
    if (!node || !node->parent)
        return false;

    return node->parent->nodes.remove_if([node](const iNodePtr &n) { return n.get() == node; }) != 0;
}


iNode *iDir::_parseNodePath(const std::string &vpath, std::string *out)
{
    iDir *curdir = this;
    iNode *node = this;
    out->clear();

    size_t pos = 0;
    while(pos != std::string::npos)
    {
        size_t start = pos;
        pos = vpath.find_first_of("/\\", start);

        std::string vname;
        if (pos == std::string::npos)
            vname = vpath.substr(start);
        else
        {
            vname = vpath.substr(start, pos - start);
            pos++; //Next symbol
        }

        if (!vname.empty())
        {
            iNode *nd = curdir->getNode( vname );

            if (!nd)
            {
                *out = vpath.substr(start);
                return node;
            }
            else
            {
                if (nd->getType() == iNode::NTYPE_DIR)
                {
                    curdir = static_cast<iDir *>(nd);
                    node = nd;
                }
                else
                    return nd;
            }
        }
    }

    return node;
}


// Creates the directory and any missing parent (a clean install has no Data/Save).
bool iDir::createDir(const std::string &path)
{
    std::string leaved;
    iNode *node = directories._parseNodePath(path, &leaved);

    if ( !node || node->getType() != NTYPE_DIR )
        return false;

    size_t begin = 0;
    while ( (begin = leaved.find_first_not_of("\\/", begin)) != std::string::npos )
    {
        size_t end = leaved.find_first_of("\\/", begin);
        const std::string name = leaved.substr(begin, end - begin);
        const std::string newPath = node->path + FSD + name;

#if defined(WIN32) && !defined(__WINE__)
        if ( !CreateDirectory(newPath.c_str(), nullptr) )
            return false;
#else
        if ( mkdir(newPath.c_str(), 0755) != 0 )
            return false;
#endif // WIN32

        auto newDir = std::make_unique<iDir>(name, newPath);
        iDir *parentDir = static_cast<iDir *>(node);
        node = newDir.get();
        parentDir->addNode(std::move(newDir));
        begin = end;
        if ( end == std::string::npos )
            break;
    }

    return true;
}

bool iDir::deleteDir(const std::string &path)
{
    std::string leaved;
    iNode *node = directories._parseNodePath(path, &leaved);

    if (node)
    {
        if ( node->getType() != NTYPE_DIR )
            return false;

        if ( !leaved.empty() ) //If not exist
            return false;

        if ( node->parent == nullptr )
            return false;

#if defined(WIN32) && !defined(__WINE__)
        if ( !RemoveDirectory(node->path.c_str()) )
            return false;
#else
        if (rmdir(node->path.c_str()) == -1)
            return false;
#endif // WIN32

        _removeNode(node);
    }
    else
        return false;

    return true;
}

DirIter iDir::readDir(const std::string &path)
{
    std::string leaved;
    iNode *node = directories._parseNodePath(path, &leaved);

    if (!node)
        return DirIter();

    if ( node->getType() != NTYPE_DIR )
        return DirIter();

    if ( !leaved.empty() ) //If not exist
        return DirIter();

    return DirIter( static_cast<iDir *>(node) );
}

void iDir::Override(iDir *nod)
{
    path = nod->path;

    while (!nod->nodes.empty())
    {
        iNodePtr nev = std::move(nod->nodes.front());
        nod->nodes.pop_front();

        iNode *old = getNode(nev->name);

        // Two directories are merged, anything else is replaced
        if ( old && nev->type == NTYPE_DIR && old->type == NTYPE_DIR )
        {
            static_cast<iDir *>(old)->Override( static_cast<iDir *>(nev.get()) );
            continue;
        }

        if (old && old != this)
            _removeNode(old);

        addNode(std::move(nev));
    }
}


iNode *iDir::findNode(const std::string &path)
{
    if (path.empty())
        return &directories;

    std::string leaved;
    iNode *node = directories._parseNodePath(path, &leaved);

    if (!node)
        return nullptr;

    if ( !leaved.empty() ) //If not exist
        return nullptr;

    return node;
}

bool iDir::fileExist(const std::string &path)
{
    iNode *tmp = findNode(path);

    if (!tmp)
        return false;

    if (tmp->getType() != NTYPE_FILE)
        return false;

    return true;
}


static FileHandlePtr HandleOnHeap(FileHandle handle)
{
    return handle.OK() ? std::make_unique<FileHandle>(std::move(handle)) : nullptr;
}

FileHandlePtr iDir::openFileAlloc(iNode *nod, const std::string &mode)
{
    return HandleOnHeap( openFile(nod, mode) );
}

FileHandlePtr iDir::openFileAlloc(const std::string &path, const std::string &mode)
{
    return HandleOnHeap( openFile(path, mode) );
}

FileHandle iDir::openFile(iNode *nod, const std::string &mode)
{
    if ( !nod || nod->getType() != NTYPE_FILE )
        return FileHandle();

    return FileHandle(nod->path, mode);
}

FileHandle iDir::openFile(const std::string &path, const std::string &mode)
{
    std::string leaved;
    iNode *node = directories._parseNodePath(path, &leaved);

    if (!node)
        return FileHandle();

    if ( !leaved.empty() ) // Not exists
    {
        if (mode.find('r') != std::string::npos) //it's must be exist for reading
            return FileHandle();

        if (node->getType() != NTYPE_DIR ) // If node not dir
            return FileHandle();

        if ( leaved.find_first_of("\\/") != std::string::npos ) // With path
            return FileHandle();

        iDir *dr = static_cast<iDir *>(node);

        std::string newPath = dr->path + FSD + leaved;

        FileHandle fhnd = FileHandle(newPath, mode);

        if (!fhnd.OK())
            return fhnd;

        dr->addNode( std::make_unique<iFile>(leaved, newPath) );
        return fhnd;
    }
    else if ( node->getType() == NTYPE_FILE ) // if exist and file
    {
        return FileHandle(node->path, mode);
    }

    return FileHandle();
}


bool iDir::deleteFile(const std::string &path)
{
    iNode *node = findNode(path);

    if (!node)
        return false;

    if (node->getType() != NTYPE_FILE)
        return false;

#if defined(WIN32) && !defined(__WINE__)
    if (DeleteFile(node->path.c_str()) == 0)
        return false;
#else
    if (remove(node->path.c_str()) != 0)
        return false;
#endif // WIN32

    _removeNode(node);

    return true;
}

bool iDir::replaceFile(iNode *source, iNode *destination)
{
    if (!source || !destination || source == destination ||
        source->type != NTYPE_FILE || destination->type != NTYPE_FILE)
        return false;
#if defined(WIN32) && !defined(__WINE__)
    if (!MoveFileExA(source->path.c_str(), destination->path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        return false;
#else
    if (std::rename(source->path.c_str(), destination->path.c_str()) != 0)
        return false;
#endif
    _removeNode(source);
    return true;
}

bool iDir::Detach(const std::string &vname)
{
    return _removeNode( getNode(vname) );
}

DirIter::DirIter(iDir *dr)
: _d(dr), _cur(dr->nodes.begin())
{
}

iNode *DirIter::getNext()
{
    if (!_d || _cur == _d->nodes.end())
        return nullptr;

    iNode *ret = _cur->get();
    _cur++;

    return ret;
}

bool DirIter::getNext(iNode **node)
{
    if (!_d || _cur == _d->nodes.end())
    {
        *node = nullptr;
        return false;
    }

    *node = _cur->get();
    _cur++;

    return true;
}

DirIter::operator bool() const
{
    return _d != nullptr;
}


FileHandle::FileHandle(const std::string &diskPath, const std::string &mode)
{
    hndl.reset( fopen(diskPath.c_str(), mode.c_str()) );

    if (mode.find('w') != std::string::npos)
        _writeMode = true;
}

bool FileHandle::OK() const
{
    return hndl != nullptr;
}

bool FileHandle::eof() const
{
    if (!hndl)
        return true;

    return feof(hndl.get()) != 0;
}



size_t FileHandle::read(void *buf, size_t num)
{
    if (!hndl)
        return 0;

    size_t sz = fread(buf, 1, num, hndl.get());

    if (sz != num)
        _ReadERR = true;

    return sz;
}

size_t FileHandle::write(const void *buf, size_t num)
{
    if (!hndl)
        return 0;

    size_t sz = fwrite(buf, 1, num, hndl.get());
    if (sz != num)
        _WriteERR = true;

    return sz;
}

size_t FileHandle::tell() const
{
    if (!hndl)
        return 0;

    return ftell(hndl.get());
}

int FileHandle::seek(long int offset, int origin)
{
    if (!hndl)
        return -100;

    return fseek(hndl.get(), offset, origin);
}

void FileHandle::close()
{
    hndl.reset();
}

bool FileHandle::FlushAndClose()
{
    FILE *file = hndl.release();
    if (!file)
        return false;
    const bool flushed = std::fflush(file) == 0 && !std::ferror(file);
    return std::fclose(file) == 0 && flushed;
}

char *FileHandle::gets(char *str, int num)
{
    if (!hndl)
        return nullptr;

    return fgets(str, num, hndl.get());
}

int FileHandle::puts(const std::string &str)
{
    if (!hndl)
        return -100;

    return fputs(str.c_str(), hndl.get());
}

int FileHandle::printf(const char *format, ...)
{
    if (!hndl)
        return -100;

    va_list args;
    va_start (args, format);

    int num = vfprintf(hndl.get(), format, args);

    va_end (args);

    return num;
}

int FileHandle::vprintf(const std::string &format, va_list args)
{
    if (!hndl)
        return -100;

    int num = vfprintf(hndl.get(), format.c_str(), args);
    return num;
}


bool FileHandle::ReadLine(std::string *out)
{
	if (!hndl)
        return false;

	out->clear();
	char buf[256];
	bool ok = false;

	while(fgets(buf, 256, hndl.get()))
	{
		ok = true;
		(*out) += buf;
		// A line that starts with a zero byte adds nothing to `out`.
		if (!out->empty() && (out->back() == '\n' || out->back() == '\r'))
			break;
	}
	return ok;
}

bool iFileHandle::readErr()
{
    bool tmp = _ReadERR;
    _ReadERR = false;
    return tmp;
}

uint8_t iFileHandle::readU8()
{
    if (!OK())
        return 0;

    uint8_t val = 0;
    if (read(&val, 1) != 1)
        _ReadERR = true;
    return val;
}

int8_t iFileHandle::readS8()
{
    if (!OK())
        return 0;

    int8_t val = 0;
    if (read(&val, 1) != 1)
        _ReadERR = true;
    return val;
}

uint16_t iFileHandle::readU16L()
{
    if (!OK())
        return 0;

    uint16_t val = 0;
    if (read(&val, 2) != 2)
        _ReadERR = true;

#ifdef BYTEORDER_LITTLE
    return val;
#else
    return ((val & 0xFF00) >> 8) | ((val & 0xFF) << 8);
#endif // BYTEORDER_LITTLE
}

int16_t iFileHandle::readS16L()
{
    if (!OK())
        return 0;

    int16_t val = 0;
    if (read(&val, 2) != 2)
        _ReadERR = true;

#ifdef BYTEORDER_LITTLE
    return val;
#else
    return ((val & 0xFF00) >> 8) | ((val & 0xFF) << 8);
#endif // BYTEORDER_LITTLE
}

uint16_t iFileHandle::readU16B()
{
    if (!OK())
        return 0;

    uint16_t val = 0;
    if (read(&val, 2) != 2)
        _ReadERR = true;

#ifdef BYTEORDER_LITTLE
    return ((val & 0xFF00) >> 8) | ((val & 0xFF) << 8);
#else
    return val;
#endif // BYTEORDER_LITTLE
}

int16_t iFileHandle::readS16B()
{
    if (!OK())
        return 0;

    int16_t val = 0;
    if (read(&val, 2) != 2)
        _ReadERR = true;

#ifdef BYTEORDER_LITTLE
    return ((val & 0xFF00) >> 8) | ((val & 0xFF) << 8);
#else
    return val;
#endif // BYTEORDER_LITTLE
}

uint32_t iFileHandle::readU32L()
{
    if (!OK())
        return 0;

    uint32_t val = 0;
    if (read(&val, 4) != 4)
        _ReadERR = true;

#ifdef BYTEORDER_LITTLE
    return val;
#else
    return ((val & 0xFF000000) >> 24) | ((val & 0xFF0000) >> 8) | ((val & 0xFF00) << 8) | ((val & 0xFF) << 24);
#endif // BYTEORDER_LITTLE
}

int32_t iFileHandle::readS32L()
{
    if (!OK())
        return 0;

    int32_t val = 0;
    if (read(&val, 4) != 4)
        _ReadERR = true;

#ifdef BYTEORDER_LITTLE
    return val;
#else
    return ((val & 0xFF000000) >> 24) | ((val & 0xFF0000) >> 8) | ((val & 0xFF00) << 8) | ((val & 0xFF) << 24);
#endif // BYTEORDER_LITTLE
}

uint32_t iFileHandle::readU32B()
{
    if (!OK())
        return 0;

    uint32_t val = 0;
    if (read(&val, 4) != 4)
        _ReadERR = true;

#ifdef BYTEORDER_LITTLE
    return ((val & 0xFF000000) >> 24) | ((val & 0xFF0000) >> 8) | ((val & 0xFF00) << 8) | ((val & 0xFF) << 24);
#else
    return val;
#endif // BYTEORDER_LITTLE
}

int32_t iFileHandle::readS32B()
{
    if (!OK())
        return 0;

    int32_t val = 0;
    if (read(&val, 4) != 4)
        _ReadERR = true;

#ifdef BYTEORDER_LITTLE
    return ((val & 0xFF000000) >> 24) | ((val & 0xFF0000) >> 8) | ((val & 0xFF00) << 8) | ((val & 0xFF) << 24);
#else
    return val;
#endif // BYTEORDER_LITTLE
}

float iFileHandle::readFloatL()
{
    if (!OK())
        return 0.0;

    float val = 0.0;
    if (read(&val, 4) != 4)
        _ReadERR = true;

#ifndef BYTEORDER_LITTLE
    uint32_t *p = static_cast<uint32_t *>(&val);
    *p = ((*p & 0xFF000000) >> 24) | ((*p & 0xFF0000) >> 8) | ((*p & 0xFF00) << 8) | ((*p & 0xFF) << 24);
#endif // BYTEORDER_LITTLE
    return val;
}

float iFileHandle::readFloatB()
{
    if (!OK())
        return 0.0;

    float val = 0.0;
    if (read(&val, 4) != 4)
        _ReadERR = true;

#ifdef BYTEORDER_LITTLE
    uint32_t *p = reinterpret_cast<uint32_t *>(&val);
    *p = ((*p & 0xFF000000) >> 24) | ((*p & 0xFF0000) >> 8) | ((*p & 0xFF00) << 8) | ((*p & 0xFF) << 24);
#endif // BYTEORDER_LITTLE
    return val;
}

bool iFileHandle::writeU8(uint8_t val)
{
    if (!OK())
        return false;

    return write(&val, 1) == 1;
}

bool iFileHandle::writeS8(int8_t val)
{
    if (!OK())
        return false;

    return write(&val, 1) == 1;
}

bool iFileHandle::writeU16L(uint16_t val)
{
    if (!OK())
        return false;

#ifndef BYTEORDER_LITTLE
    val = ((val & 0xFF00) >> 8) | ((val & 0xFF) << 8);
#endif // BYTEORDER_LITTLE
    return write(&val, 2) == 2;
}

bool iFileHandle::writeS16L(int16_t val)
{
    if (!OK())
        return false;

#ifndef BYTEORDER_LITTLE
    val = ((val & 0xFF00) >> 8) | ((val & 0xFF) << 8);
#endif // BYTEORDER_LITTLE
    return write(&val, 2) == 2;
}

bool iFileHandle::writeU16B(uint16_t val)
{
    if (!OK())
        return false;

#ifdef BYTEORDER_LITTLE
    val = ((val & 0xFF00) >> 8) | ((val & 0xFF) << 8);
#endif // BYTEORDER_LITTLE
    return write(&val, 2) == 2;
}

bool iFileHandle::writeS16B(int16_t val)
{
    if (!OK())
        return false;

#ifdef BYTEORDER_LITTLE
    val = ((val & 0xFF00) >> 8) | ((val & 0xFF) << 8);
#endif // BYTEORDER_LITTLE
    return write(&val, 2) == 2;
}

bool iFileHandle::writeU32L(uint32_t val)
{
    if (!OK())
        return false;

#ifndef BYTEORDER_LITTLE
    val = ((val & 0xFF000000) >> 24) | ((val & 0xFF0000) >> 8) | ((val & 0xFF00) << 8) | ((val & 0xFF) << 24);
#endif // BYTEORDER_LITTLE
    return write(&val, 4) == 4;
}

bool iFileHandle::writeS32L(int32_t val)
{
    if (!OK())
        return false;

#ifndef BYTEORDER_LITTLE
    val = ((val & 0xFF000000) >> 24) | ((val & 0xFF0000) >> 8) | ((val & 0xFF00) << 8) | ((val & 0xFF) << 24);
#endif // BYTEORDER_LITTLE
    return write(&val, 4) == 4;
}

bool iFileHandle::writeU32B(uint32_t val)
{
    if (!OK())
        return false;

#ifdef BYTEORDER_LITTLE
    val = ((val & 0xFF000000) >> 24) | ((val & 0xFF0000) >> 8) | ((val & 0xFF00) << 8) | ((val & 0xFF) << 24);
#endif // BYTEORDER_LITTLE
    return write(&val, 4) == 4;
}

bool iFileHandle::writeS32B(int32_t val)
{
    if (!OK())
        return false;

#ifdef BYTEORDER_LITTLE
    val = ((val & 0xFF000000) >> 24) | ((val & 0xFF0000) >> 8) | ((val & 0xFF00) << 8) | ((val & 0xFF) << 24);
#endif // BYTEORDER_LITTLE
    return write(&val, 4) == 4;
}

bool iFileHandle::writeFloatL(float val)
{
    if (!OK())
        return false;

#ifndef BYTEORDER_LITTLE
    uint32_t *p = static_cast<uint32_t *>(&val);
    *p = ((*p & 0xFF000000) >> 24) | ((*p & 0xFF0000) >> 8) | ((*p & 0xFF00) << 8) | ((*p & 0xFF) << 24);
#endif // BYTEORDER_LITTLE
    return write(&val, 4) == 4;
}

bool iFileHandle::writeFloatB(float val)
{
    if (!OK())
        return false;

#ifdef BYTEORDER_LITTLE
    uint32_t *p = reinterpret_cast<uint32_t *>(&val);
    *p = ((*p & 0xFF000000) >> 24) | ((*p & 0xFF0000) >> 8) | ((*p & 0xFF00) << 8) | ((*p & 0xFF) << 24);
#endif // BYTEORDER_LITTLE
    return write(&val, 4) == 4;
}

}
