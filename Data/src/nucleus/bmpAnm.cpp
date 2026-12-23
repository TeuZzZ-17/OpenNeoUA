// NC_STACK_bmpanim: animated bitmap (VANM/ANM).
#include "common/includes.h"
#include "nucleus/nucleas.h"
#include "nucleus/rsrc.h"
#include "nucleus/bitmap.h"
#include "nucleus/bmpAnm.h"
#include "common/utils.h"

#include <memory>
#include <utility>



size_t NC_STACK_bmpanim::Init(IDVList &stak)
{
//        IDVList::iterator it = stak->find(BANM_ATT_NAME);
//            (*it).id = RSRC_ATT_NAME;

    if ( !NC_STACK_bitmap::Init(stak) )
        return 0;

    _pData = static_cast<ResBmpAnm *>(getRsrc_pData());
    _frmAdd = 1;
    _animType = 0;
    _leftTime = 0;
    _curFrame = 0;

    _animType = stak.Get<int32_t>(BANM_ATT_ANIMTYPE, 0);

    return 1;
}

size_t NC_STACK_bmpanim::Deinit()
{
    return NC_STACK_bitmap::Deinit();
}


size_t NC_STACK_bmpanim::LoadingFromIFF(IFFile **file)
{

    IFFile *mfile = *file;

    int16_t animType = 0;
    int16_t version = 0;
    int16_t offset = 0;
    std::string anmName;

    while ( true )
    {
        int v8 = mfile->parse();
        if ( v8 == IFFile::IFF_ERR_EOC )
            break;
        if ( v8 )
            return 0;

        if ( mfile->GetCurrentChunk().Is(TAG_STRC) )
        {
            version = mfile->readS16B();
            offset = mfile->readS16B();
            animType = mfile->readS16B();
            char buf[250] = {};
            const size_t got = mfile->read(buf, sizeof(buf));

            if ( version >= 1 )
            {
                // The offset counts from the chunk start: the three shorts come first.
                const int nameStart = offset - 6;
                if ( nameStart >= 0 && (size_t)nameStart < got && got <= sizeof(buf) )
                    anmName.assign( buf + nameStart, strnlen(buf + nameStart, got - nameStart) );
            }
            mfile->parse();
        }
        else
        {
            mfile->skipChunk();
        }
    }

    if ( !version )
        return 0;

    IDVList stak {
        {RSRC_ATT_NAME, anmName},
        {BANM_ATT_NAME, anmName},
        {BANM_ATT_ANIMTYPE, (int32_t)animType}};

    return Init( stak );
}

size_t NC_STACK_bmpanim::SavingIntoIFF(IFFile **file)
{
    IFFile *mfile = *file;

    std::string a3 = getRsrc_name();

    if ( a3.empty() )
    {
        return 0;
    }

    rsrc_func66_arg sv;
    sv.OpenedStream = 1;
    sv.filename = a3.c_str();
    sv.file = nullptr;

    if ( rsrc_func66(&sv) != 1 )
    {
        ypa_log_out("bmpanim.class/OM_SAVETOIFF: couldn't save resource.\n");
        return 0;
    }

    if ( mfile->pushChunk(TAG_BANI, TAG_FORM, -1) )
    {
        return 0;
    }

    mfile->pushChunk(0, TAG_STRC, -1);

    mfile->writeS16B(1); //version
    mfile->writeS16B(6); //offset of name
    mfile->writeS16B(_animType);

    mfile->write(a3.c_str(), a3.size() + 1);
    mfile->popChunk();
    return mfile->popChunk() == IFFile::IFF_ERR_OK;
}

static bool ReadNameBlock(FSMgr::iFileHandle *fil, std::string &buf)
{
    const auto size = fil->readS16B();
    if (fil->readErr() || size <= 0)
        return false;

    buf.resize(size);
    return fil->read(buf.data(), buf.size()) == buf.size();
}

bool NC_STACK_bmpanim::ReadClassName(FSMgr::iFileHandle *fil, ResBmpAnm *arg)
{
    std::string buf;
    if (!ReadNameBlock(fil, buf))
        return false;

    arg->ClassName = buf.substr(0, buf.find('\0'));
    return !arg->ClassName.empty();
}

bool NC_STACK_bmpanim::ReadBitmapNames(FSMgr::iFileHandle *fil, ResBmpAnm *arg)
{
    std::string buf;
    if (!ReadNameBlock(fil, buf))
        return false;

    arg->BitmapNames = Stok::Split(buf, std::string("\0", 1));

    if (arg->BitmapNames.empty())
        return false;

    arg->Bitmaps.resize( arg->BitmapNames.size() );

    for (size_t i = 0; i < arg->BitmapNames.size(); ++i)
    {
        arg->Bitmaps[i] = Nucleus::CTFInit<NC_STACK_bitmap>(arg->ClassName, {
            {NC_STACK_rsrc::RSRC_ATT_NAME, arg->BitmapNames[i]},
            {NC_STACK_rsrc::RSRC_ATT_DONTCOPY, (int32_t)1}} );

        if ( !arg->Bitmaps[i] )
            return false;
    }

    return true;
}

bool NC_STACK_bmpanim::ReadTexCoords(FSMgr::iFileHandle *fil, ResBmpAnm *arg)
{
    const auto cnt = fil->readS16B();

    if (fil->readErr() || cnt < 0)
        return false;

    if (arg->Bitmaps.size())
        arg->TexCoords.reserve( arg->Bitmaps.size() );

    for (int i = 0; i < cnt; i++)
    {
        arg->TexCoords.emplace_back();
        std::vector<tUtV> &coords = arg->TexCoords.back();

        const auto ttmp = fil->readS16B();

        if (fil->readErr() || ttmp < 0)
            return false;

        coords.resize(ttmp);
        for (size_t j = 0; j < coords.size(); j++)
        {
            uint8_t uv[2];
            if (fil->read(uv, 2) != 2)
                return false;

            coords[j].tu = (float)uv[0] / 256.0;
            coords[j].tv = (float)uv[1] / 256.0;
        }
        i += ttmp;
    }

    return true;
}

static bool BindFrame(ResBmpAnm &anim, BAnmFrameCache &frame)
{
    if (frame.FrameID < 0 || frame.TexCoordsID < 0 ||
        std::cmp_greater_equal(frame.FrameID, anim.Bitmaps.size()) ||
        std::cmp_greater_equal(frame.TexCoordsID, anim.TexCoords.size()))
        return false;

    frame.pTexCoords = &anim.TexCoords[frame.TexCoordsID];
    frame.pBitmap = anim.Bitmaps[frame.FrameID];
    return frame.pBitmap != nullptr;
}

bool NC_STACK_bmpanim::ReadFrameData(FSMgr::iFileHandle *fil, ResBmpAnm *arg)
{
    const auto cnt = fil->readS16B();

    if (fil->readErr() || cnt <= 0)
        return false;

    arg->FrameData.resize(cnt);

    for (int16_t i = 0; i < cnt; ++i)
    {
        BAnmFrameCache &frm = arg->FrameData[i];

        frm.FrameTime = fil->readS32B();
        frm.FrameID = fil->readS16B();
        frm.TexCoordsID = fil->readS16B();

        if (fil->readErr() || !BindFrame(*arg, frm))
            return false;
    }
    return true;
}

static ResBmpAnm *bmpanim_read_stream(FSMgr::iFileHandle *pfile, IFFile *iff)
{
    if ( iff )
    {
        if ( (iff->parse() | iff->parse()) != IFFile::IFF_ERR_OK )
            return nullptr;
    }

    if ( !pfile->OK() )
        return nullptr;

    auto pdata = std::make_unique<ResBmpAnm>();
    if (!NC_STACK_bmpanim::ReadClassName(pfile, pdata.get()) ||
        !NC_STACK_bmpanim::ReadBitmapNames(pfile, pdata.get()) ||
        !NC_STACK_bmpanim::ReadTexCoords(pfile, pdata.get()) ||
        !NC_STACK_bmpanim::ReadFrameData(pfile, pdata.get()))
        pdata.reset();

    if (iff)
    {
        iff->parse();
        iff->parse();
    }

    return pdata.release();
}

static ResBmpAnm *bmpanim_load_from_file_handle(FSMgr::FileHandle fil)
{
    if ( !fil.OK() )
        return nullptr;

    IFFile iffOpened;
    IFFile *iff = nullptr;
    FSMgr::iFileHandle *pfile = &fil;

    uint32_t tmp = fil.readU32B();
    fil.seek(0, SEEK_SET);

    if ( tmp == TAG_FORM )
    {
        iffOpened = IFFile(std::move(fil));
        pfile = &iffOpened;
        iff = &iffOpened;
    }

    return bmpanim_read_stream(pfile, iff);
}

static void bmpanim_SkipEmbeddedChunk(IFFile *mfile)
{
    if ( mfile && !mfile->parse() )
        mfile->skipChunk();
}

ResBmpAnm *NC_STACK_bmpanim::LoadFromFile(const std::string &name, IFFile *iff)
{
    if ( iff )
        return bmpanim_read_stream(iff, iff);

    const std::string path = std::string("rsrc:rsrcpool/") + name;
    IFFile::SetLooseOverride overrideInfo;
    FSMgr::FileHandle fil = IFFile::UAOpenFileWithSetLooseOverride(path, "rb", &overrideInfo, "NC_STACK_bmpanim::LoadFromFile");
    if ( !fil.OK() )
        return nullptr;

    ResBmpAnm *pdata = bmpanim_load_from_file_handle(std::move(fil));
    if ( pdata )
    {
        IFFile::ReportSetLooseOverrideUsed(overrideInfo);
        return pdata;
    }

    if ( overrideInfo.active )
    {
        IFFile::ReportSetLooseOverrideFailed(overrideInfo, "loose file existed but failed to load; vanilla fallback used.");

        FSMgr::FileHandle vanilla = IFFile::UAOpenFileVanilla(path, "rb");
        if ( vanilla.OK() )
            pdata = bmpanim_load_from_file_handle(std::move(vanilla));
    }

    return pdata;
}

ResBmpAnm * NC_STACK_bmpanim::ConstructBAnm(const std::string &className, std::vector<std::string> *a2, std::vector< std::vector<tUtV> >*a3, int num, BAnmFrame *frames)
{
    if (!a2 || !a3 || !frames || num <= 0)
        return nullptr;

    auto banm = std::make_unique<ResBmpAnm>();

    banm->ClassName = className;
    banm->BitmapNames = *a2;

    banm->Bitmaps.resize( banm->BitmapNames.size() );

    for (size_t i = 0; i < banm->BitmapNames.size(); i++)
    {
        banm->Bitmaps[i] = Nucleus::CTFInit<NC_STACK_bitmap>(className,
           {{NC_STACK_rsrc::RSRC_ATT_NAME, banm->BitmapNames[i]},
            {NC_STACK_rsrc::RSRC_ATT_DONTCOPY, (int32_t)1}} );

        if ( !banm->Bitmaps[i] )
            return nullptr;
    }

    banm->TexCoords = *a3;

    banm->FrameData.resize(num);

    for (int i = 0; i < num; i++)
    {
        BAnmFrameCache &out = banm->FrameData.at(i);
        BAnmFrame &in = frames[i];

        out.FrameTime = in.FrameTime;
        out.FrameID = in.FrameID;
        out.TexCoordsID = in.TexCoordsID;

        if (!BindFrame(*banm, out))
            return nullptr;
    }

    return banm.release();
}

// Create bmpanim resource node and fill rsrc field data
rsrc * NC_STACK_bmpanim::rsrc_func64(IDVList &stak)
{
    stak.Add(RSRC_ATT_TOTAIL, (int32_t)1);

    rsrc *res = NC_STACK_bitmap::rsrc_func64(stak);// rsrc_func64
    if ( res )
    {

        const std::string a1 = stak.Get<std::string>(BANM_ATT_CLASSNAME, "");
        if ( !a1.empty() )
        {
            std::vector<std::string> *titles = stak.Get<std::vector<std::string> *>(BANM_ATT_FILE_TITLES, nullptr);
            std::vector< std::vector<tUtV> > *opls = stak.Get< std::vector< std::vector<tUtV> >* >(BANM_ATT_OUTLINES, nullptr);
            int num = stak.Get<int32_t>(BANM_ATT_FRAMECNT, 0);
            BAnmFrame *v7 = stak.Get<BAnmFrame *>(BANM_ATT_SEQDATA, nullptr);

            if ( titles && opls && num && v7 )
                res->data = ConstructBAnm(a1, titles, opls, num, v7);
        }
        else
        {
            const std::string v9 = stak.Get<std::string>(RSRC_ATT_NAME, "");
            IFFile *iff = stak.Get<IFFile *>(RSRC_ATT_PIFFFILE, nullptr);
            if ( !v9.empty() )
            {
                if ( iff && !stak.Get<int32_t>(RSRC_ATT_SKIP_SET_LOOSE_OVERRIDE, 0) )
                {
                    IFFile::SetLooseOverride overrideInfo;
                    FSMgr::FileHandle fil = IFFile::UAOpenFileWithSetLooseEmbeddedOverride(v9, "rb", &overrideInfo, "NC_STACK_bmpanim::rsrc_func64");
                    if ( fil.OK() )
                    {
                        res->data = bmpanim_load_from_file_handle(std::move(fil));
                        if ( res->data )
                        {
                            IFFile::ReportSetLooseOverrideUsed(overrideInfo);
                            bmpanim_SkipEmbeddedChunk(iff);
                        }
                        else
                        {
                            IFFile::ReportSetLooseOverrideFailed(overrideInfo, "loose embedded override existed but failed to load; embedded SET.BAS fallback used.");
                        }
                    }
                }

                if ( !res->data )
                {
                    res->data = LoadFromFile(v9, iff);
                }
            }
        }

        if ( !res->data )
        {
            rsrc_func65(res);
            return nullptr;
        }

    }
    return res;
}

size_t NC_STACK_bmpanim::rsrc_func65(rsrc *res)
{
    ResBmpAnm *v5 = static_cast<ResBmpAnm *>(res->data);

    if ( v5 )
    {
        delete v5;
        res->data = nullptr;
    }
    return NC_STACK_bitmap::rsrc_func65(res);
}

bool NC_STACK_bmpanim::WriteClassName(FSMgr::iFileHandle *fil, ResBmpAnm *t1)
{
    if ( !fil->writeS16B( t1->ClassName.size() + 1 ) )
        return false;

    if ( fil->write( t1->ClassName.c_str(),  t1->ClassName.size() + 1) != t1->ClassName.size() + 1 )
        return false;
    return true;
}

bool NC_STACK_bmpanim::WriteBitmapNames(FSMgr::iFileHandle *fil, ResBmpAnm *t1)
{
    size_t sz = 0;
    for (std::string &n : t1->BitmapNames)
        sz += n.size() + 1;

    if ( !fil->writeS16B(sz) )
        return false;

    for (std::string &n : t1->BitmapNames)
    {
        sz = n.size() + 1;
        if ( fil->write(n.c_str(), sz) != sz )
            return false;
    }

    return true;
}

bool NC_STACK_bmpanim::WriteTexCoords(FSMgr::iFileHandle *fil, ResBmpAnm *t1)
{
    size_t num = 0;
    for(auto &n : t1->TexCoords)
        num += n.size();

    if ( !fil->writeS16B(num) )
        return false;

    for(auto &n : t1->TexCoords)
    {
        if ( !fil->writeS16B(n.size()) )
            return false;

        for (tUtV uv : n)
        {
            if ( !(fil->writeU8(uv.tu * 256.0)
                 && fil->writeU8(uv.tv * 256.0)) )
                return false;
        }
    }

    return true;
}

bool NC_STACK_bmpanim::WriteFrameData(FSMgr::iFileHandle *fil, ResBmpAnm *t1)
{
    if ( !fil->writeS16B(t1->FrameData.size()) )
        return false;

    for(const BAnmFrameCache &f : t1->FrameData)
    {
        if ( !(fil->writeS32B(f.FrameTime)
            && fil->writeS16B(f.FrameID)
            && fil->writeS16B(f.TexCoordsID) ) )
            return false;
    }
    return true;
}

bool NC_STACK_bmpanim::WriteToFile(ResBmpAnm *banm, const std::string &name, IFFile *iff)
{
    IFFile iffOpened;
    FSMgr::iFileHandle *pfile = iff;

    if ( !iff )
    {
        iffOpened = IFFile::UAOpenIFFile( std::string("rsrc:rsrcpool/") + name, "wb" );
        if (!iffOpened.OK())
            return false;

        pfile = &iffOpened;
        iff = &iffOpened;
    }

    if (iff)
    {
        if ( (iff->pushChunk(TAG_VANM, TAG_FORM, -1) | iff->pushChunk(0, TAG_DATA, -1)) != IFFile::IFF_ERR_OK )
            return false;
    }


    bool wok = false;

    if ( WriteClassName(pfile, banm) )
    {
        if ( WriteBitmapNames(pfile, banm) )
        {
            if ( WriteTexCoords(pfile, banm) )
            {
                if ( WriteFrameData(pfile, banm) )
                    wok = true;
            }
        }
    }

    if (iff)
    {
        iff->popChunk();
        iff->popChunk();
    }

    return wok;
}

size_t NC_STACK_bmpanim::rsrc_func66(rsrc_func66_arg *sv)
{
    if ( !_pData )
        return 0;

    IFFile *mfile = nullptr;
    const char *resName = nullptr;

    if ( sv->OpenedStream == 1 )
    {
        resName = sv->filename;

        if ( !sv->filename )
            return 0;
    }
    else
    {
        mfile = sv->file;
        if ( !mfile )
            return 0;
    }
    if ( WriteToFile(_pData, resName, mfile) )
        return sv->OpenedStream;
    return 0;
}

void NC_STACK_bmpanim::SetTime(int32_t timeStamp, int32_t frameTime)
{
    if ( frameTime == -1 )
    {
        _curFrame += _frmAdd;

        if (_curFrame >= (int32_t)_pData->FrameData.size())
        {
            if ( _animType )
            {
                _curFrame = _pData->FrameData.size() - 1;
                _frmAdd = -1;
            }
            else
            {
                _curFrame = 0;
            }
        }
        else if (_curFrame < 0)
        {
            _curFrame = 0;
            _frmAdd = 1;
        }
    }
    else if ( timeStamp != _timeStamp )
    {
        _timeStamp = timeStamp;
        _leftTime += frameTime;

        while ( true )
        {
            BAnmFrameCache &frm = _pData->FrameData[_curFrame];
            if (_leftTime < frm.FrameTime)
                break;

            _leftTime -= frm.FrameTime;

            _curFrame += _frmAdd;

            if (_curFrame >= (int32_t)_pData->FrameData.size())
            {
                if ( _animType )
                {
                    _curFrame = _pData->FrameData.size() - 1;
                    _frmAdd = -1;
                }
                else
                {
                    _curFrame = 0;
                }
            }
            else if (_curFrame < 0)
            {
                _curFrame = 0;
                _frmAdd = 1;
            }
        }
    }
}



void NC_STACK_bmpanim::setBANM_animType(int newType)
{
    _animType = newType;
}

ResBitmap * NC_STACK_bmpanim::GetBitmap(int frameid)
{
    if (frameid == -1)
        return _pData->FrameData[_curFrame].pBitmap->GetBitmap();

    return _pData->FrameData.at(frameid).pBitmap->GetBitmap();
}

std::vector<tUtV> &NC_STACK_bmpanim::GetOutline(int frameid /* = -1 */)
{
    if (frameid == -1)
        return *(_pData->FrameData[_curFrame].pTexCoords);

    return *(_pData->FrameData.at(frameid).pTexCoords);
}

int NC_STACK_bmpanim::getBMD_width()
{
    return 0;
}

int NC_STACK_bmpanim::getBMD_height()
{
    return 0;
}


int NC_STACK_bmpanim::getBANM_animtype()
{
    return _animType;
}

void NC_STACK_bmpanim::PrepareTexture( bool force )
{
    if (!_pData)
        return;

    for(NC_STACK_bitmap *bitm : _pData->Bitmaps)
        bitm->PrepareTexture(force);
}

uint32_t NC_STACK_bmpanim::GetFramesCount() const
{
    return _pData->FrameData.size();
}

uint32_t NC_STACK_bmpanim::GetCurrentFrameID() const
{
    return _curFrame;
}
