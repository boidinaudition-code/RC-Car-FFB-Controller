#include "cyd_ui/render.hpp"

namespace rc::cyd_ui {
namespace {
bool render(SnapshotView input, Pages paint, StripeBuffer& stripe, StripeSink sink,
            StripeHashes* previous,bool force) {
  if(!paint || !sink.write) return false;
  const contracts::Dashboard offline{};
  const auto& model=input.snapshot?input.snapshot->dashboard:offline;
  for(int n=0;n<kStripeCount;++n) {
    const int y=n*kStripeRows;
    paint(model,y,stripe);
    const auto hash=hash_stripe(stripe);
    if(!previous || force || (*previous)[n]!=hash) {
      if(!sink.write(sink.context,y,stripe.data(),stripe.size()))return false;
      if(previous)(*previous)[n]=hash;
    }
  }
  return true;
}
}
bool render_frame(SnapshotView input,const Pages& pages,StripeBuffer& stripe,StripeSink sink) {
  return render(input,pages,stripe,sink,nullptr,true);
}
bool render_frame_partial(SnapshotView input,const Pages& pages,StripeBuffer& stripe,
                          StripeSink sink,StripeHashes& prev_hashes,bool force_full) {
  return render(input,pages,stripe,sink,&prev_hashes,force_full);
}
} // namespace rc::cyd_ui
