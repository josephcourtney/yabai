#include <assert.h>
#include <stdio.h>
#include "../../src/misc/creation_revision.h"
int main(void)
{
    struct creation_title_history h={0};
    assert(creation_revision_accept(&h,5,5,0,7));
    creation_title_record(&h,9);
    assert(creation_revision_accept(&h,5,6,0,7));
    assert(!creation_revision_accept(&h,5,7,0,7));
    creation_title_record(&h,7);
    assert(!creation_revision_accept(&h,5,7,0,7));
    assert(creation_revision_accept(&h,7,7,2,7));
    creation_title_record(&h,0);
    assert(!creation_revision_accept(&h,7,8,2,7));
    for(unsigned i=0;i<CREATION_TITLE_CAP;++i) creation_title_record(&h,9);
    assert(creation_revision_accept(&h,8,8+CREATION_TITLE_CAP,3,7));
    assert(!creation_revision_accept(&h,7,8+CREATION_TITLE_CAP,2,7));
    assert(!creation_revision_accept(&h,9,8,3,7));
    puts("creation revision: unrelated titles, target invalidation, unknown IDs, non-title changes and ring loss passed");
}
