// OBJ models come from the user: a broken line must refuse the file, never read or write out of range.
#include <cstdio>
#include <fstream>
#include "common/includes.h"
#include "common/utils.h"
#include "nucleus/obj3d.h"
#include "nucleus/sklt.h"
#include "nucleus/skeleton.h"

namespace
{
int failures = 0;

void Check(bool ok, const char *what)
{
    if (!ok)
    {
        std::printf("FAIL %s\n", what);
        ++failures;
    }
}

bool Loads(const std::string &faces)
{
    const std::string path = "obj_reader_test.obj";
    {
        std::ofstream out(path, std::ios::binary);
        out << "v 0 0 0\nv 1 0 0\nv 1 1 0\nvt 0 0\n" << faces;
    }

    NC_STACK_Obj3D *model = Nucleus::CInit<NC_STACK_Obj3D>();
    FSMgr::FileHandle file(path, "rb");
    const bool loaded = model->LoadFromFile(&file);
    file.close();
    model->Delete();
    std::remove(path.c_str());
    return loaded;
}
}

int main()
{
    Nucleus::ClassList.push_back( Nucleus::MakeClassDescr<NC_STACK_Obj3D>() );
    Nucleus::ClassList.push_back( Nucleus::MakeClassDescr<NC_STACK_skeleton>() );

    Check(Loads("f 1/1/1 2/1/1 3/1/1\n"), "a full face is read");
    Check(Loads("f 1 2 3\nf 1//1 2//1 3//1\n"), "faces without texture are read");
    Check(Loads("f 1/1/1/9/9/9 2 3\n"), "extra slashes are ignored");
    Check(Loads("usemtl\nmtllib\nv\n"), "short lines are ignored");
    Check(!Loads("f 1 2 4\n"), "a vertex past the end is refused");
    Check(!Loads("f -1 -2 -3\n"), "relative vertices are refused");
    Check(!Loads("f a b c\n"), "text in place of a number is refused");
    Check(!Loads("f 1/2 2/2 3/2\n"), "a texture point past the end is refused");
    Check(!Loads("f 1 2 3 1 2 3 1 2 3 1 2 3 1\n"), "a face with too many corners is refused");

    Check(StrToInt32Or("08x", 5) == 8, "leading digits, always decimal");
    Check(StrToInt32Or("", 5) == 5 && StrToInt32Or("abc", 5) == 5, "no number gives the fallback");
    Check(StrToInt32Or("99999999999", 5) == 5, "too large gives the fallback");

    std::printf("obj reader: %d failures\n", failures);
    return failures != 0;
}
